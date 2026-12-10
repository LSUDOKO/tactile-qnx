/*
 * libmtouch-virtio.so: a Touch DDK driver for virtio-input multitouch
 * devices (QEMU -device virtio-multitouch-pci, or any virtio 1.0 host).
 *
 * The mtouch service loads it from mtouch.conf ("driver = virtio") and calls
 * mtouch_driver_init(). We attach to the PCI device, read the touch surface
 * from the virtio config, attach to the Input Events library and start one
 * receive thread. The device interrupt arrives as a pulse; each complete
 * evdev frame becomes one mtouch_driver_process_packet() call.
 *
 * Options (comma separated, in mtouch.conf):
 *   index=N     which virtio-multitouch device (default 0)
 *   mmio=ADDR   use the virtio-mmio device at this physical address instead of PCI
 *               (a QNX Hypervisor vdev's "loc", or an Arm "virt" machine slot)
 *   irq=N       interrupt of the mmio device (default: none, poll every 2 ms)
 *   prio=N      receive thread priority (default 21)
 *   poll=MS     poll period in ms; 0 = interrupt plus a 20 ms safety poll (default 0)
 *   stats=PATH  stats resource manager path (default /dev/tactile/stats, "none" to disable)
 *   rate_us=N   deliver at most one move frame every N microseconds (default 0 = all);
 *               mtouch can change it at run time (min_event_interval in mtouch.conf)
 *   trace=1     insert a kernel trace event per packet (class USER, code TRACE_FRAME,
 *               data: frame number, latency in us) for tracelogger / System Profiler
 *   fault=N     crash on purpose after N frames, to demonstrate restart (default 0 = never)
 *   verbose=1   log every frame (slog2 severity DEBUG1)
 *
 * Messages go to slogger2: read them with `slog2info`.
 *   invert_x=1, invert_y=1, swap_xy=1
 *               mirror or rotate the surface for a panel mounted another way
 *               (swap is applied first, then the inversions)
 */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <sys/trace.h>
#include <input/mtouch_driver.h>

#include "log.h"
#include "stats.h"
#include "vinput.h"
#include "virtio_pci.h"
#include "virtq.h"

#define PULSE_IRQ   (_PULSE_CODE_MINAVAIL + 0)
#define PULSE_TICK  (_PULSE_CODE_MINAVAIL + 1)
#define PULSE_STOP  (_PULSE_CODE_MINAVAIL + 2)

#define QUEUE_MAX   64

#define TRACE_FRAME (_NTO_TRACE_USERFIRST + 100)

#define TDEV_MAGIC  0x74616374u     /* "tact" */

struct tdev {
    uint32_t         magic;         /* first field: see set_event_rate() */
    struct vpci      pci;
    struct virtq     q;
    struct vi_parser parser;
    struct vi_frame  pkt;           /* the frame mtouch reads through the callbacks */
    struct mtouch_device *mt;
    int32_t  xmin, ymin;
    uint32_t caps;                  /* MTOUCH_CAPABILITIES_* the device supports */
    uint32_t event_seq;             /* last sequence id given to mtouch */
    int32_t  pmin, major_min, minor_min, orient_min;
    int      chid, coid, iid;
    timer_t  timer;
    pthread_t thread;
    uint64_t min_interval_ns;       /* event-rate limit; written by mtouch's thread */
    uint64_t last_deliver;          /* ClockCycles() of the last packet */
    int      pending;               /* a merged move is waiting to go out */
    /* options */
    unsigned index, prio, poll_ms, verbose, trace;
    uint64_t mmio_addr;
    int      mmio_irq;
    unsigned invert_x, invert_y, swap_xy;
    unsigned long fault_after;
    char     stats_path[64];
    struct tactile_stats st;
};

static uint64_t cps;    /* ClockCycles() per second */
static struct tdev *g_last;     /* the most recently started device */

static uint64_t cycles_to_ns(uint64_t c)
{
    return (uint64_t)((double)c * 1e9 / (double)cps);
}

/* ---- Touch DDK callbacks: read one digit out of the frame (the "packet") ---- */

/*
 * The contact id is the slot index: unique among fingers that are down, stable
 * for the life of a touch, and always below max_touchpoints. The evdev tracking
 * id can grow without bound (any host may pick it), so it is only logged.
 */
static int get_contact_id(void *packet, uint8_t idx, uint32_t *id, void *arg)
{
    struct vi_frame *f = packet;
    (void)arg;
    if (idx >= f->nslots)
        return -1;
    *id = idx;
    return 0;
}

static int is_contact_down(void *packet, uint8_t idx, int *valid, void *arg)
{
    struct vi_frame *f = packet;
    (void)arg;
    if (idx >= f->nslots)
        return -1;
    *valid = f->c[idx].down;
    return 0;
}

static int get_coords(void *packet, uint8_t idx, int32_t *x, int32_t *y, void *arg)
{
    struct vi_frame *f = packet;
    struct tdev *td = arg;
    if (idx >= f->nslots)
        return -1;
    int32_t px = f->c[idx].x - td->xmin, py = f->c[idx].y - td->ymin;
    int32_t w = (int32_t)td->st.width, h = (int32_t)td->st.height;
    if (td->swap_xy) {
        int32_t t = px; px = py; py = t;
        t = w; w = h; h = t;
    }
    *x = td->invert_x ? w - 1 - px : px;
    *y = td->invert_y ? h - 1 - py : py;
    return 0;
}

/*
 * Optional axes. Each callback is only registered when the device config
 * reports the axis (see read_surface), so mtouch never asks for one we lack.
 * Values are passed on in device units, shifted to start at 0.
 */
static int get_touch_pressure(void *packet, uint8_t idx, uint32_t *pressure, void *arg)
{
    struct vi_frame *f = packet;
    struct tdev *td = arg;
    if (idx >= f->nslots)
        return -1;
    *pressure = (uint32_t)(f->c[idx].pressure - td->pmin);
    return 0;
}

static int get_touch_width(void *packet, uint8_t idx, uint32_t *width, void *arg)
{
    struct vi_frame *f = packet;
    struct tdev *td = arg;
    if (idx >= f->nslots)
        return -1;
    *width = (uint32_t)(f->c[idx].major - td->major_min);
    return 0;
}

/* evdev: a device without ABS_MT_TOUCH_MINOR has round contacts (minor = major) */
static int get_touch_height(void *packet, uint8_t idx, uint32_t *height, void *arg)
{
    struct vi_frame *f = packet;
    struct tdev *td = arg;
    if (idx >= f->nslots)
        return -1;
    if (td->caps & MTOUCH_CAPABILITIES_HEIGHT)
        *height = (uint32_t)(f->c[idx].minor - td->minor_min);
    else
        *height = (uint32_t)(f->c[idx].major - td->major_min);
    return 0;
}

static int get_touch_orientation(void *packet, uint8_t idx, uint32_t *orientation, void *arg)
{
    struct vi_frame *f = packet;
    struct tdev *td = arg;
    if (idx >= f->nslots)
        return -1;
    *orientation = (uint32_t)(f->c[idx].orientation - td->orient_min);
    return 0;
}

/*
 * One id per touch event, rising without gaps, as the header asks ("commonly
 * a value that is incremented continuously"). Two things were learned on QNX
 * 8.0 and are not in the docs: libinputevents calls this once per event with
 * packet == NULL, and an id that repeats for every finger of a frame makes
 * its event queue hand out the previous finger's data again. So the counter
 * lives in the device handle (arg) and steps on every call.
 */
static void get_seq_id(void *packet, uint32_t *seq_id, void *arg)
{
    static uint32_t fallback;
    struct tdev *td = arg;

    (void)packet;
    *seq_id = td ? ++td->event_seq : ++fallback;
}

static int get_down_count(void *packet, uint32_t *count, void *arg)
{
    (void)arg;
    *count = ((struct vi_frame *)packet)->down_count;
    return 0;
}

/* ---- receive path ---- */

/* Hand the parser's current frame to mtouch as one packet. */
static void deliver(struct tdev *td, uint64_t t0)
{
    td->pkt = td->parser.frame;
    td->pending = 0;
    td->last_deliver = ClockCycles();
    mtouch_driver_process_packet(td->mt, &td->pkt, td, 0);
    td->st.frames++;
    if (td->pkt.down_count > td->st.max_down)
        td->st.max_down = td->pkt.down_count;
    uint64_t ns = cycles_to_ns(ClockCycles() - t0);
    stats_latency(&td->st, ns);
    if (td->trace)
        trace_logi(TRACE_FRAME, td->pkt.seq, (unsigned)(ns / 1000));
    if (td->verbose)
        tactile_log(SLOG2_DEBUG1, "frame %llu down=%u (%d,%d)",
                    (unsigned long long)td->st.frames, td->pkt.down_count,
                    td->pkt.c[0].x, td->pkt.c[0].y);
    if (td->fault_after && td->st.frames >= td->fault_after) {
        tactile_log(SLOG2_CRITICAL, "fault injection after %lu frames: crashing now",
                    td->fault_after);
        raise(SIGSEGV);
    }
}

/*
 * Event-rate limit (Touch DDK set_event_rate). A touch or a release always
 * goes out at once. A move that arrives sooner than the interval after the
 * last packet is held: the next move replaces it, so mtouch gets the newest
 * position, never a stale one. A held move goes out when the interval has
 * passed, on the next event or the next timer tick.
 */
static int too_soon(struct tdev *td)
{
    uint64_t interval = __atomic_load_n(&td->min_interval_ns, __ATOMIC_RELAXED);

    return interval && cycles_to_ns(ClockCycles() - td->last_deliver) < interval;
}

/*
 * The docs call dev "the handle to the device driver". We take that to be
 * the pointer mtouch_driver_init() returned, and check the magic number in
 * case it is some other handle; then the newest device is used.
 */
static int set_event_rate(void *dev, uint32_t min_event_interval_us)
{
    struct tdev *td = dev;

    if (!td || td->magic != TDEV_MAGIC)
        td = g_last;
    if (!td)
        return -1;

    __atomic_store_n(&td->min_interval_ns, (uint64_t)min_event_interval_us * 1000u, __ATOMIC_RELAXED);
    td->st.min_interval_us = min_event_interval_us;
    return 0;
}

/* Take every event the device has written; hand each finished frame to mtouch. */
static unsigned drain(struct tdev *td, uint64_t t0)
{
    uint16_t id;
    const void *buf;
    uint32_t len;
    unsigned n = 0;

    while (virtq_pop(&td->q, &id, &buf, &len)) {
        struct virtio_input_event ev;

        memcpy(&ev, buf, sizeof(ev));
        virtq_push(&td->q, id);
        n++;
        td->st.events++;
        if (!vi_parser_feed(&td->parser, &ev))
            continue;

        if (vi_same_contacts(&td->pkt, &td->parser.frame) && too_soon(td)) {
            td->pending = 1;
            td->st.coalesced++;
            continue;
        }
        deliver(td, t0);
    }
    if (td->pending && !too_soon(td))
        deliver(td, t0);
    td->st.ignored = td->parser.ignored;
    if (n)
        vpci_notify(&td->pci, 0);   /* buffers are back on the ring */
    return n;
}

/*
 * The device reported an error and waits for a reset (virtio spec 2.1.2).
 * Re-initialise it in place, and lift every finger first: the device has
 * forgotten its contacts, so their release would never arrive and the app
 * would be left with a stuck touch.
 */
static void recover(struct tdev *td, uint64_t t0)
{
    tactile_log(SLOG2_ERROR, "device needs reset: re-initialising");
    if (vi_parser_release_all(&td->parser))
        deliver(td, t0);
    if (vpci_reinit(&td->pci, &td->q, QUEUE_MAX, sizeof(struct virtio_input_event)) != 0) {
        tactile_log(SLOG2_CRITICAL, "re-initialisation failed: exiting so the supervisor restarts mtouch");
        abort();
    }
    td->st.resets++;
    vpci_notify(&td->pci, 0);
}

static int start_timer(struct tdev *td, unsigned ms)
{
    struct sigevent ev;
    struct itimerspec its = { 0 };

    SIGEV_PULSE_INIT(&ev, td->coid, td->prio, PULSE_TICK, 0);
    SIGEV_MAKE_UPDATEABLE(&ev);
    MsgRegisterEvent(&ev, td->coid);
    if (timer_create(CLOCK_MONOTONIC, &ev, &td->timer) == -1)
        return -1;
    its.it_value.tv_nsec = its.it_interval.tv_nsec = (long)ms * 1000000L;
    return timer_settime(td->timer, 0, &its, NULL);
}

static void *recv_thread(void *arg)
{
    struct tdev *td = arg;
    struct sigevent ev;
    struct _pulse pulse;

    /* I/O privilege for InterruptAttachEvent/InterruptUnmask from this thread too */
    ThreadCtl(_NTO_TCTL_IO, 0);

    /* interrupt -> pulse on our channel; the kernel masks the line until we unmask */
    td->iid = -1;
    if (td->poll_ms == 0 && td->pci.irq >= 0) {
        SIGEV_PULSE_INIT(&ev, td->coid, td->prio, PULSE_IRQ, 0);
        SIGEV_MAKE_UPDATEABLE(&ev);
        MsgRegisterEvent(&ev, td->coid);
        td->iid = InterruptAttachEvent(td->pci.irq, &ev, _NTO_INTR_FLAGS_TRK_MSK);
        if (td->iid == -1)
            tactile_log(SLOG2_WARNING, "InterruptAttachEvent(%d): %s, polling instead",
                        td->pci.irq, strerror(errno));
    }
    /* a slow safety poll with interrupts, or the real poll without them */
    start_timer(td, td->iid == -1 ? (td->poll_ms ? td->poll_ms : 2) : 20);
    td->st.irq = td->iid == -1 ? -1 : td->pci.irq;

    for (;;) {
        if (MsgReceivePulse(td->chid, &pulse, sizeof(pulse), NULL) == -1)
            continue;
        uint64_t t0 = ClockCycles();
        switch (pulse.code) {
        case PULSE_IRQ:
            td->st.irqs++;
            vpci_read_isr(&td->pci);    /* acknowledge, de-asserts INTx */
            drain(td, t0);
            InterruptUnmask(td->pci.irq, td->iid);
            break;
        case PULSE_TICK:
            if (vpci_status(&td->pci) & VIRTIO_STATUS_NEEDS_RESET) {
                recover(td, t0);
                break;
            }
            if (drain(td, t0))
                td->st.polls++;
            break;
        case PULSE_STOP:
            return NULL;
        }
    }
}

/* ---- options ---- */

static void parse_options(struct tdev *td, const char *options)
{
    char *copy, *tok, *save = NULL;

    if (!options || !(copy = strdup(options)))
        return;
    for (tok = strtok_r(copy, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
        char *val = strchr(tok, '=');
        if (!val)
            continue;
        *val++ = '\0';
        if (!strcmp(tok, "index"))        td->index = strtoul(val, NULL, 0);
        else if (!strcmp(tok, "mmio"))    td->mmio_addr = strtoull(val, NULL, 0);
        else if (!strcmp(tok, "irq"))     td->mmio_irq = (int)strtol(val, NULL, 0);
        else if (!strcmp(tok, "prio"))    td->prio = strtoul(val, NULL, 0);
        else if (!strcmp(tok, "poll"))    td->poll_ms = strtoul(val, NULL, 0);
        else if (!strcmp(tok, "fault"))   td->fault_after = strtoul(val, NULL, 0);
        else if (!strcmp(tok, "rate_us")) set_event_rate(td, (uint32_t)strtoul(val, NULL, 0));
        else if (!strcmp(tok, "verbose")) td->verbose = strtoul(val, NULL, 0);
        else if (!strcmp(tok, "trace"))   td->trace = strtoul(val, NULL, 0);
        else if (!strcmp(tok, "invert_x")) td->invert_x = strtoul(val, NULL, 0);
        else if (!strcmp(tok, "invert_y")) td->invert_y = strtoul(val, NULL, 0);
        else if (!strcmp(tok, "swap_xy")) td->swap_xy = strtoul(val, NULL, 0);
        else if (!strcmp(tok, "stats"))   snprintf(td->stats_path, sizeof(td->stats_path), "%s", val);
        /* unknown options belong to mtouch itself (width, height, ...) */
    }
    free(copy);
}

/* ---- device setup ---- */

static int read_surface(struct tdev *td)
{
    struct virtio_input_absinfo abs;
    unsigned nslots = 1;

    memset(td->st.name, 0, sizeof(td->st.name));
    vpci_input_cfg(&td->pci, VIRTIO_INPUT_CFG_ID_NAME, 0, td->st.name, sizeof(td->st.name) - 1);

    if (vpci_input_cfg(&td->pci, VIRTIO_INPUT_CFG_ABS_INFO, ABS_MT_SLOT, &abs, sizeof(abs)))
        nslots = abs.max + 1;   /* evdev: slots run min..max inclusive; vi_parser_init clamps */
    if (vpci_input_cfg(&td->pci, VIRTIO_INPUT_CFG_ABS_INFO, ABS_MT_POSITION_X, &abs, sizeof(abs)) == 0) {
        tactile_log(SLOG2_ERROR, "'%s' is not a multitouch device", td->st.name);
        return -1;
    }
    td->xmin = (int32_t)abs.min;
    td->st.width = abs.max - abs.min + 1;
    if (vpci_input_cfg(&td->pci, VIRTIO_INPUT_CFG_ABS_INFO, ABS_MT_POSITION_Y, &abs, sizeof(abs)) == 0)
        return -1;
    td->ymin = (int32_t)abs.min;
    td->st.height = abs.max - abs.min + 1;

    /* optional axes: advertise only what this device really reports */
    td->caps = MTOUCH_CAPABILITIES_CONTACT_ID | MTOUCH_CAPABILITIES_COORDS |
               MTOUCH_CAPABILITIES_CONTACT_COUNT | MTOUCH_CAPABILITIES_SEQ_ID |
               MTOUCH_CAPABILITIES_RATE_SET;
    if (vpci_input_cfg(&td->pci, VIRTIO_INPUT_CFG_ABS_INFO, ABS_MT_PRESSURE, &abs, sizeof(abs))) {
        td->caps |= MTOUCH_CAPABILITIES_PRESSURE;
        td->pmin = (int32_t)abs.min;
    }
    if (vpci_input_cfg(&td->pci, VIRTIO_INPUT_CFG_ABS_INFO, ABS_MT_TOUCH_MAJOR, &abs, sizeof(abs))) {
        td->caps |= MTOUCH_CAPABILITIES_WIDTH;
        td->major_min = (int32_t)abs.min;
    }
    if (vpci_input_cfg(&td->pci, VIRTIO_INPUT_CFG_ABS_INFO, ABS_MT_TOUCH_MINOR, &abs, sizeof(abs))) {
        td->caps |= MTOUCH_CAPABILITIES_HEIGHT;
        td->minor_min = (int32_t)abs.min;
    }
    if (vpci_input_cfg(&td->pci, VIRTIO_INPUT_CFG_ABS_INFO, ABS_MT_ORIENTATION, &abs, sizeof(abs))) {
        td->caps |= MTOUCH_CAPABILITIES_ORIENTATION;
        td->orient_min = (int32_t)abs.min;
    }

    vi_parser_init(&td->parser, nslots);
    td->st.nslots = td->parser.frame.nslots;
    return 0;
}

static void teardown(struct tdev *td)
{
    if (td->mt)
        mtouch_driver_detach(td->mt);
    vpci_close(&td->pci);
    if (td->coid != -1)
        ConnectDetach(td->coid);
    if (td->chid != -1)
        ChannelDestroy(td->chid);
    free(td);
}

/* ---- entry points called by mtouch ---- */

void *mtouch_driver_init(const char *options)
{
    struct tdev *td;
    uint64_t t_start = ClockCycles();
    pthread_attr_t pattr;
    struct sched_param sp;
    int err;
    /* zeroed: the real structure has more ("internal use") fields than the docs list */
    mtouch_driver_params_t params = { 0 };
    mtouch_driver_funcs_t funcs = {
        .get_contact_id  = get_contact_id,
        .is_contact_down = is_contact_down,
        .get_coords      = get_coords,
        .get_down_count  = get_down_count,
        .get_seq_id      = get_seq_id,
        .set_event_rate  = set_event_rate,
    };

    cps = SYSPAGE_ENTRY(qtime)->cycles_per_sec;
    if (!(td = calloc(1, sizeof(*td))))
        return NULL;
    td->magic = TDEV_MAGIC;
    td->chid = td->coid = -1;
    td->mmio_irq = -1;
    td->prio = 21;
    snprintf(td->stats_path, sizeof(td->stats_path), "/dev/tactile/stats");
    parse_options(td, options);
    tactile_log_init((int)td->verbose);

    if (ThreadCtl(_NTO_TCTL_IO, 0) == -1) {     /* port I/O for PCI config on x86 */
        tactile_log(SLOG2_ERROR, "ThreadCtl(_NTO_TCTL_IO): %s", strerror(errno));
        free(td);
        return NULL;
    }
    if (td->mmio_addr) {
        if (vmmio_open(&td->pci, td->mmio_addr, td->mmio_irq, VIRTIO_ID_INPUT) != 0) {
            free(td);
            return NULL;
        }
    } else if (vpci_open(&td->pci, td->index, VIRTIO_PCI_DID_INPUT) != 0) {
        tactile_log(SLOG2_ERROR, "no virtio-input device #%u: %s", td->index, strerror(errno));
        free(td);
        return NULL;
    }
    if (vpci_init_device(&td->pci) != 0 || read_surface(td) != 0 ||
        vpci_setup_queue(&td->pci, 0, &td->q, QUEUE_MAX, sizeof(struct virtio_input_event)) != 0)
        goto fail;
    vpci_driver_ok(&td->pci);
    vpci_notify(&td->pci, 0);   /* the queue is full of empty buffers */

    if ((td->chid = ChannelCreate(_NTO_CHF_PRIVATE)) == -1 ||
        (td->coid = ConnectAttach(0, 0, td->chid, _NTO_SIDE_CHANNEL, 0)) == -1)
        goto fail;

    if (td->caps & MTOUCH_CAPABILITIES_PRESSURE)
        funcs.get_touch_pressure = get_touch_pressure;
    if (td->caps & MTOUCH_CAPABILITIES_WIDTH) {
        funcs.get_touch_width = get_touch_width;
        funcs.get_touch_height = get_touch_height;
    }
    if (td->caps & MTOUCH_CAPABILITIES_ORIENTATION)
        funcs.get_touch_orientation = get_touch_orientation;
    params.capabilities = td->caps;
    if (td->caps & MTOUCH_CAPABILITIES_WIDTH)
        params.capabilities |= MTOUCH_CAPABILITIES_HEIGHT;   /* minor falls back to major */
    params.flags = 0;
    params.max_touchpoints = td->st.nslots;
    params.width = td->swap_xy ? td->st.height : td->st.width;
    params.height = td->swap_xy ? td->st.width : td->st.height;
    if (!(td->mt = mtouch_driver_attach(&params, &funcs))) {
        tactile_log(SLOG2_ERROR, "mtouch_driver_attach failed");
        goto fail;
    }

    if (strcmp(td->stats_path, "none") != 0)
        stats_serve(&td->st, td->stats_path);

    pthread_attr_init(&pattr);
    pthread_attr_setinheritsched(&pattr, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&pattr, SCHED_FIFO);
    sp.sched_priority = (int)td->prio;
    pthread_attr_setschedparam(&pattr, &sp);
    if ((err = pthread_create(&td->thread, &pattr, recv_thread, td)) == EPERM) {
        /* not allowed to set this priority (e.g. no "prio" ability): run at mtouch's own */
        tactile_log(SLOG2_WARNING, "priority %u refused, using the inherited priority", td->prio);
        err = pthread_create(&td->thread, NULL, recv_thread, td);
    }
    pthread_attr_destroy(&pattr);
    if (err != EOK)
        goto fail;
    pthread_setname_np(td->thread, "tactile-rx");

    g_last = td;
    td->st.start_ns = cycles_to_ns(ClockCycles() - t_start);
    tactile_log(SLOG2_INFO, "'%s' ready: %u slots, %ux%u, irq %d, started in %llu us",
                td->st.name, td->st.nslots, td->st.width, td->st.height, td->pci.irq,
                (unsigned long long)(td->st.start_ns / 1000));
    return td;

fail:
    teardown(td);
    return NULL;
}

void mtouch_driver_fini(void *dev)
{
    struct tdev *td = dev;

    if (!td)
        return;
    if (g_last == td)
        g_last = NULL;
    MsgSendPulse(td->coid, -1, PULSE_STOP, 0);
    pthread_join(td->thread, NULL);
    if (td->iid != -1)
        InterruptDetach(td->iid);
    timer_delete(td->timer);
    teardown(td);
}

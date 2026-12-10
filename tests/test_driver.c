/*
 * Host test for the Touch DDK glue in src/mtouch_virtio.c.
 *
 * The real driver source is compiled here against tests/qnx-shim. Below it a
 * fake virtio device writes events into the real virtqueue; above it a fake
 * mtouch reads each packet back through the driver's own callbacks, the way
 * the mtouch service does. The QNX kernel calls (channels, pulses, interrupt
 * attach/unmask) are small fakes, so the real receive thread runs end to end:
 * interrupt pulse -> drain -> parse -> mtouch_driver_process_packet().
 *
 * Build and run: make test
 */
#include "../src/mtouch_virtio.c"

#include <assert.h>
#include <stdarg.h>
#include <sys/dispatch.h>
#include <sys/wait.h>
#include <unistd.h>

/* ---- fake QNX kernel: one pulse queue ---- */

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  cv = PTHREAD_COND_INITIALIZER;
static int pulses[64], npulses;
static int unmasks, notifies, isr_reads, attach_irq = -2;

static void push_pulse(int code)
{
    pthread_mutex_lock(&mu);
    pulses[npulses++] = code;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
}

int MsgReceivePulse(int chid, void *p, size_t n, void *info)
{
    struct _pulse *pulse = p;
    pthread_mutex_lock(&mu);
    while (!npulses)
        pthread_cond_wait(&cv, &mu);
    pulse->code = (int8_t)pulses[0];
    memmove(pulses, pulses + 1, sizeof(int) * (size_t)--npulses);
    pthread_mutex_unlock(&mu);
    return 0;
}
int MsgSendPulse(int coid, int prio, int code, int value) { push_pulse(code); return 0; }
int ThreadCtl(int cmd, void *data) { return 0; }
int ChannelCreate(unsigned flags) { return 3; }
int ChannelDestroy(int chid) { return 0; }
int ConnectAttach(uint32_t nd, pid_t pid, int chid, unsigned index, int flags) { return 4; }
int ConnectDetach(int coid) { return 0; }
int MsgRegisterEvent(struct sigevent *ev, int coid) { return 0; }
int MsgReply(rcvid_t rcvid, long status, const void *msg, size_t bytes) { return 0; }
int InterruptAttachEvent(int irq, const struct sigevent *ev, unsigned flags) { attach_irq = irq; return 7; }
int InterruptDetach(int id) { return 0; }
int InterruptUnmask(int irq, int id) { __atomic_add_fetch(&unmasks, 1, __ATOMIC_SEQ_CST); return 0; }
uint64_t ClockCycles(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}
static struct qtime_entry qtime = { 1000000000u };   /* ClockCycles above counts ns */
struct qtime_entry *__shim_qtime(void) { return &qtime; }
void SIGEV_PULSE_INIT(struct sigevent *e, int coid, int prio, int code, int value)
{
    memset(e, 0, sizeof(*e));
    e->sigev_notify = SIGEV_NONE;   /* a real timer that delivers nothing */
}
void SIGEV_MAKE_UPDATEABLE(struct sigevent *e) {}

/* slogger2: keep the last message; slog2_fail makes it refuse, like a denied policy */
static char last_log[256];
static int last_sev, slog2_fail, host_default, registered_verbosity = -1;
int slog2_register(slog2_buffer_set_config_t *c, slog2_buffer_t *h, uint32_t flags)
{
    registered_verbosity = c->verbosity_level;
    assert(c->num_buffers == 1 && !strcmp(c->buffer_set_name, "tactile"));
    h[0] = (slog2_buffer_t)last_log;
    return 0;
}
int slog2f(slog2_buffer_t b, uint16_t code, uint8_t sev, const char *fmt, ...)
{
    va_list ap;
    if (slog2_fail || (!b && !host_default))    /* NULL needs a process default buffer */
        return -1;
    va_start(ap, fmt);
    vsnprintf(last_log, sizeof(last_log), fmt, ap);
    va_end(ap);
    last_sev = sev;
    return 0;
}

/* resource manager: never started in this test (stats=none) */
int iofunc_read_verify(resmgr_context_t *c, io_read_t *m, iofunc_ocb_t *o, int *nb) { return 0; }
int iofunc_write_verify(resmgr_context_t *c, io_write_t *m, iofunc_ocb_t *o, int *nb) { return 0; }
ssize_t resmgr_msgget(resmgr_context_t *c, void *m, size_t n, size_t off) { return -1; }
void iofunc_func_init(unsigned a, resmgr_connect_funcs_t *b, unsigned c, resmgr_io_funcs_t *d) {}
void iofunc_attr_init(iofunc_attr_t *a, mode_t m, iofunc_attr_t *d, void *i) {}
dispatch_t *dispatch_create(void) { return NULL; }
int dispatch_destroy(dispatch_t *d) { return 0; }
dispatch_context_t *dispatch_context_alloc(dispatch_t *d) { return NULL; }
dispatch_context_t *dispatch_block(dispatch_context_t *c) { return NULL; }
int dispatch_handler(dispatch_context_t *c) { return 0; }
int resmgr_attach(dispatch_t *d, resmgr_attr_t *a, const char *p, enum _file_type t, unsigned f,
                  const resmgr_connect_funcs_t *cf, const resmgr_io_funcs_t *io, void *h) { return -1; }

/* ---- fake virtio device: QEMU's virtio-multitouch config ---- */

/* 1: a richer panel (e.g. a host touchscreen passed through with
 * virtio-input-host-pci) that also reports pressure, size and orientation */
static int dev_full_axes;

int vpci_open(struct vpci *d, unsigned index, uint16_t did)
{
    memset(d, 0, sizeof(*d));
    d->irq = 11;
    if (index != 0) {
        errno = ENODEV;
        return -1;
    }
    return 0;
}
int vpci_init_device(struct vpci *d) { return 0; }

static uint64_t mmio_opened_at;
static int mmio_opened_irq;
int vmmio_open(struct vpci *d, uint64_t addr, int irq, uint32_t device_id)
{
    assert(device_id == VIRTIO_ID_INPUT);
    vpci_open(d, 0, 0);
    d->irq = irq;
    mmio_opened_at = addr;
    mmio_opened_irq = irq;
    return 0;
}
void vpci_driver_ok(struct vpci *d) {}
void vpci_notify(struct vpci *d, uint16_t q) { __atomic_add_fetch(&notifies, 1, __ATOMIC_SEQ_CST); }
uint8_t vpci_read_isr(struct vpci *d) { isr_reads++; return 1; }

static int dev_status, reinits, reinit_fails, trace_events;
uint8_t vpci_status(struct vpci *d) { return (uint8_t)__atomic_load_n(&dev_status, __ATOMIC_SEQ_CST); }
int trace_logi(int code, unsigned d1, unsigned d2)
{
    assert(code == TRACE_FRAME && d1 > 0);
    trace_events++;
    return 0;
}
void vpci_close(struct vpci *d) { free(d->qmem); d->qmem = NULL; }

int vpci_setup_queue(struct vpci *d, uint16_t qidx, struct virtq *q, uint16_t max, uint32_t buflen)
{
    d->qmem_len = (virtq_mem_size(max, buflen) + 4095) & ~(size_t)4095;
    d->qmem = aligned_alloc(4096, d->qmem_len);
    memset(d->qmem, 0, d->qmem_len);
    virtq_init(q, d->qmem, (uint64_t)(uintptr_t)d->qmem, max, buflen);
    return 0;
}

int vpci_reinit(struct vpci *d, struct virtq *q, uint16_t max, uint32_t buflen)
{
    if (reinit_fails)
        return -1;
    free(d->qmem);
    reinits++;
    __atomic_store_n(&dev_status, 0, __ATOMIC_SEQ_CST);
    return vpci_setup_queue(d, 0, q, max, buflen);
}

uint8_t vpci_input_cfg(struct vpci *d, uint8_t select, uint8_t subsel, void *out, uint8_t outlen)
{
    struct virtio_input_absinfo a = { 0, 0x7fff, 0, 0, 0 };
    if (select == VIRTIO_INPUT_CFG_ABS_INFO && dev_full_axes &&
        (subsel == ABS_MT_PRESSURE || subsel == ABS_MT_TOUCH_MAJOR || subsel == ABS_MT_ORIENTATION)) {
        a.min = subsel == ABS_MT_PRESSURE ? 10 : 0;     /* pressure runs 10..255 */
        a.max = 255;
        memcpy(out, &a, outlen < sizeof(a) ? outlen : sizeof(a));
        return sizeof(a);
    }
    if (select == VIRTIO_INPUT_CFG_ID_NAME) {
        snprintf(out, outlen, "QEMU Virtio MultiTouch");
        return 22;
    }
    if (select != VIRTIO_INPUT_CFG_ABS_INFO)
        return 0;
    if (subsel == ABS_MT_SLOT)
        a.max = 10;
    else if (subsel != ABS_MT_POSITION_X && subsel != ABS_MT_POSITION_Y)
        return 0;
    memcpy(out, &a, outlen < sizeof(a) ? outlen : sizeof(a));
    return sizeof(a);
}

/* device side: put one event in the next free buffer */
static void dev_send(struct virtq *q, uint16_t type, uint16_t code, int32_t value)
{
    static uint16_t next_avail;
    struct virtio_input_event ev = { type, code, (uint32_t)value };
    uint16_t id = q->avail->ring[next_avail++ % q->size];

    memcpy((void *)(uintptr_t)q->desc[id].addr, &ev, sizeof(ev));
    q->used->ring[q->used->idx % q->size].id = id;
    q->used->ring[q->used->idx % q->size].len = sizeof(ev);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    q->used->idx++;
}

/* ---- fake mtouch: read every packet back through the driver's callbacks ---- */

static mtouch_driver_params_t got_params;
static mtouch_driver_funcs_t got_funcs;
struct digit { uint32_t id; int32_t x, y; uint32_t pressure, w, h, orient; };
struct packet { uint32_t down, seq; struct digit d[VI_MAX_SLOTS]; };
static struct packet packets[32];
static int npackets, detached;

struct mtouch_device *mtouch_driver_attach(mtouch_driver_params_t *p, mtouch_driver_funcs_t *f)
{
    got_params = *p;
    got_funcs = *f;
    return (struct mtouch_device *)&got_params;
}
void mtouch_driver_detach(struct mtouch_device *dev) { detached++; }

void mtouch_driver_process_packet(struct mtouch_device *dev, void *pkt, void *arg, unsigned flags)
{
    struct packet p = { 0 };
    uint32_t n = 0;

    got_funcs.get_down_count(pkt, &n, arg);
    for (uint8_t i = 0; i < got_params.max_touchpoints; i++) {
        int valid = 0;
        assert(got_funcs.is_contact_down(pkt, i, &valid, arg) == 0);
        if (!valid)
            continue;
        struct digit *d = &p.d[p.down++];
        assert(got_funcs.get_contact_id(pkt, i, &d->id, arg) == 0);
        assert(got_funcs.get_coords(pkt, i, &d->x, &d->y, arg) == 0);
        assert(d->id < got_params.max_touchpoints);
        if (got_funcs.get_touch_pressure)
            assert(got_funcs.get_touch_pressure(pkt, i, &d->pressure, arg) == 0);
        if (got_funcs.get_touch_width) {
            assert(got_funcs.get_touch_width(pkt, i, &d->w, arg) == 0);
            assert(got_funcs.get_touch_height(pkt, i, &d->h, arg) == 0);
        }
        if (got_funcs.get_touch_orientation)
            assert(got_funcs.get_touch_orientation(pkt, i, &d->orient, arg) == 0);
    }
    assert(p.down == n);    /* get_down_count agrees with the digits */
    got_funcs.get_seq_id(NULL, &p.seq, arg);    /* as libinputevents does on QNX 8.0: no packet */
    assert(got_funcs.is_contact_down(pkt, got_params.max_touchpoints, &(int){0}, arg) == -1);
    pthread_mutex_lock(&mu);
    packets[npackets++] = p;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
}

static void wait_packets(int n)
{
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += 5;
    pthread_mutex_lock(&mu);
    while (npackets < n)
        assert(pthread_cond_timedwait(&cv, &mu, &until) == 0);
    pthread_mutex_unlock(&mu);
}

static void touch(struct virtq *q, int slot, int id, int x, int y)
{
    dev_send(q, EV_ABS, ABS_MT_SLOT, slot);
    dev_send(q, EV_ABS, ABS_MT_TRACKING_ID, id);
    dev_send(q, EV_ABS, ABS_MT_POSITION_X, x);
    dev_send(q, EV_ABS, ABS_MT_POSITION_Y, y);
}

static void syn(struct virtq *q) { dev_send(q, EV_SYN, SYN_REPORT, 0); }

int main(void)
{
    struct tdev *td;

    /* no device at index 1: init fails cleanly */
    /* mtouch has its own slogger2 buffer: use it, do not register a second set */
    host_default = 1;
    tactile_log(SLOG2_INFO, "hello %d", 1);
    assert(!strcmp(last_log, "tactile: hello 1") && registered_verbosity == -1);
    host_default = 0;           /* from here on: no default buffer, so our own set */

    assert(mtouch_driver_init("index=1,stats=none") == NULL);
    assert(strstr(last_log, "no virtio-input device #1") && last_sev == SLOG2_ERROR);
    assert(registered_verbosity == SLOG2_INFO);
    slog2_fail = 1;                 /* slogger2 refuses: falls back to stderr, no crash */
    tactile_log(SLOG2_INFO, "this line on stderr is the slog2 fallback, expected");
    slog2_fail = 0;

    td = mtouch_driver_init("stats=none,prio=30");
    assert(td);
    assert(got_params.max_touchpoints == 11);               /* ABS_MT_SLOT max 10 -> 11 slots */
    assert(got_params.width == 32768 && got_params.height == 32768);
    /* QEMU's device has no pressure or size axes: not advertised, no callbacks */
    assert(got_params.capabilities == (MTOUCH_CAPABILITIES_CONTACT_ID |
                                       MTOUCH_CAPABILITIES_COORDS |
                                       MTOUCH_CAPABILITIES_CONTACT_COUNT |
                                       MTOUCH_CAPABILITIES_SEQ_ID |
                                       MTOUCH_CAPABILITIES_RATE_SET));
    assert(!got_funcs.get_touch_pressure && !got_funcs.get_touch_width);
    assert(td->prio == 30 && !strcmp(td->st.name, "QEMU Virtio MultiTouch"));
    assert(strstr(last_log, "ready: 11 slots") && last_sev == SLOG2_INFO);
    while (attach_irq == -2)
        usleep(1000);
    assert(attach_irq == 11);

    /* frame 1: one finger down */
    touch(&td->q, 0, 100, 1000, 2000);
    syn(&td->q);
    push_pulse(PULSE_IRQ);
    wait_packets(1);
    assert(packets[0].down == 1 && packets[0].d[0].id == 0);
    assert(packets[0].d[0].x == 1000 && packets[0].d[0].y == 2000);
    assert(packets[0].seq == 1);    /* sequence ids: one per call, rising */
    {
        uint32_t a = 0, b = 0;
        got_funcs.get_seq_id(NULL, &a, td);
        got_funcs.get_seq_id(NULL, &b, td);
        assert(a == 2 && b == 3);
    }

    /* frames 2 and 3 in one interrupt: second finger, then first one moves */
    touch(&td->q, 3, 101, 30000, 30000);
    syn(&td->q);
    dev_send(&td->q, EV_ABS, ABS_MT_SLOT, 0);
    dev_send(&td->q, EV_ABS, ABS_MT_POSITION_X, 1500);
    syn(&td->q);
    dev_send(&td->q, EV_SYN, SYN_REPORT, 0);   /* empty frame: not passed on */
    push_pulse(PULSE_IRQ);
    wait_packets(3);
    assert(packets[1].down == 2 && packets[1].d[1].id == 3);
    assert(packets[2].down == 2 && packets[2].d[0].x == 1500);

    /* all fingers up, delivered by the safety poll instead of an interrupt */
    dev_send(&td->q, EV_ABS, ABS_MT_SLOT, 0);
    dev_send(&td->q, EV_ABS, ABS_MT_TRACKING_ID, -1);
    dev_send(&td->q, EV_ABS, ABS_MT_SLOT, 3);
    dev_send(&td->q, EV_ABS, ABS_MT_TRACKING_ID, -1);
    syn(&td->q);
    push_pulse(PULSE_TICK);
    wait_packets(4);
    assert(packets[3].down == 0);

    assert(td->st.frames == 4 && td->st.irqs == 2 && td->st.polls == 1);
    assert(td->st.max_down == 2 && td->st.events == 19);
    assert(unmasks == 2 && isr_reads == 2 && notifies >= 3);
    {
        char buf[2048];
        int n = stats_render(&td->st, buf, sizeof(buf));
        assert(n > 0 && strstr(buf, "frames      4") && strstr(buf, "max_down    2"));
        assert(strstr(buf, "event_rate  unlimited\n"));

        /* percentiles come from the histogram: 98 fast frames, 2 slow ones */
        struct tactile_stats s = { 0 };
        assert(stats_percentile_us(&s, 99) == 0);
        for (int i = 0; i < 98; i++)
            stats_latency(&s, 5000);        /* 5 us: bucket "< 8 us" */
        stats_latency(&s, 900000);          /* 900 us: bucket "< 1024 us" */
        stats_latency(&s, 900000);
        assert(stats_percentile_us(&s, 50) == 8 && stats_percentile_us(&s, 98) == 8);
        assert(stats_percentile_us(&s, 99) == 1024 && stats_percentile_us(&s, 100) == 1024);

        /* "reset" clears the counters and keeps the device identity */
        assert(stats_command(&td->st, "resetx") == -1 && stats_command(&td->st, "rm -rf") == -1);
        assert(td->st.frames == 4);
        assert(stats_command(&td->st, "reset\n") == 0);
        assert(td->st.frames == 0 && td->st.irqs == 0 && td->st.lat_max_ns == 0);
        assert(td->st.nslots == 11 && !strcmp(td->st.name, "QEMU Virtio MultiTouch"));
    }
    mtouch_driver_fini(td);
    assert(detached == 1);
    detached = 0;

    /* a device with pressure, size and orientation: advertised and read back */
    dev_full_axes = 1;
    td = mtouch_driver_init("stats=none");
    assert(td);
    assert(got_params.capabilities & MTOUCH_CAPABILITIES_PRESSURE);
    assert(got_params.capabilities & MTOUCH_CAPABILITIES_WIDTH);
    assert(got_params.capabilities & MTOUCH_CAPABILITIES_HEIGHT);
    assert(got_params.capabilities & MTOUCH_CAPABILITIES_ORIENTATION);
    npackets = 0;
    touch(&td->q, 1, 5, 400, 500);
    dev_send(&td->q, EV_ABS, ABS_MT_PRESSURE, 110);
    dev_send(&td->q, EV_ABS, ABS_MT_TOUCH_MAJOR, 40);
    dev_send(&td->q, EV_ABS, ABS_MT_ORIENTATION, 3);
    syn(&td->q);
    push_pulse(PULSE_IRQ);
    wait_packets(1);
    assert(packets[0].d[0].pressure == 100);            /* 110 - min 10 */
    assert(packets[0].d[0].w == 40 && packets[0].d[0].h == 40);   /* no minor axis: round */
    assert(packets[0].d[0].orient == 3);
    mtouch_driver_fini(td);
    dev_full_axes = 0;
    npackets = 0;

    /* event-rate limit: moves inside the interval are merged, touch and release never */
    td = mtouch_driver_init("stats=none,rate_us=1000");
    assert(td && td->st.min_interval_us == 1000);
    assert(got_funcs.set_event_rate(td, 5000) == 0 && td->st.min_interval_us == 5000);
    /* a handle that is not ours (the docs do not pin it down): the newest device is used */
    assert(got_funcs.set_event_rate(&got_params, 200000) == 0);     /* mtouch asks for 200 ms */
    assert(td->st.min_interval_us == 200000);
    touch(&td->q, 0, 1, 100, 100);
    syn(&td->q);
    for (int i = 1; i <= 5; i++) {
        dev_send(&td->q, EV_ABS, ABS_MT_POSITION_X, 100 + i);
        syn(&td->q);
    }
    push_pulse(PULSE_IRQ);
    wait_packets(1);
    while (__atomic_load_n(&td->st.coalesced, __ATOMIC_SEQ_CST) < 5)
        usleep(1000);
    assert(npackets == 1 && packets[0].d[0].x == 100);  /* the touch went out, 5 moves held */
    usleep(210000);
    push_pulse(PULSE_TICK);                             /* interval over: newest position */
    wait_packets(2);
    assert(packets[1].d[0].x == 105 && packets[1].seq == 2);    /* second packet delivered */
    dev_send(&td->q, EV_ABS, ABS_MT_POSITION_X, 300);
    syn(&td->q);
    dev_send(&td->q, EV_ABS, ABS_MT_TRACKING_ID, -1);
    syn(&td->q);
    push_pulse(PULSE_IRQ);
    wait_packets(3);
    assert(packets[2].down == 0 && td->st.coalesced == 6);  /* release not delayed */
    {
        char buf[2048];
        stats_render(&td->st, buf, sizeof(buf));
        assert(strstr(buf, "one frame per 200000 us") && strstr(buf, "coalesced   6"));
    }
    mtouch_driver_fini(td);
    npackets = 0;

    /* device error (DEVICE_NEEDS_RESET): fingers are lifted, the device is
     * re-initialised in place, and touch works again; trace=1 marks each packet */
    td = mtouch_driver_init("stats=none,trace=1");
    touch(&td->q, 0, 1, 10, 10);
    touch(&td->q, 1, 2, 20, 20);
    syn(&td->q);
    push_pulse(PULSE_IRQ);
    wait_packets(1);
    assert(packets[0].down == 2);
    __atomic_store_n(&dev_status, VIRTIO_STATUS_NEEDS_RESET, __ATOMIC_SEQ_CST);
    push_pulse(PULSE_TICK);
    wait_packets(2);
    assert(packets[1].down == 0);                       /* no stuck touch */
    while (__atomic_load_n(&td->st.resets, __ATOMIC_SEQ_CST) < 1)
        usleep(1000);
    assert(reinits == 1 && strstr(last_log, "device needs reset"));
    touch(&td->q, 0, 9, 7, 8);
    syn(&td->q);
    push_pulse(PULSE_IRQ);
    wait_packets(3);
    assert(packets[2].down == 1 && packets[2].d[0].x == 7);
    assert(trace_events == 3);
    mtouch_driver_fini(td);
    npackets = 0;

    /* mmio=ADDR selects the virtio-mmio transport; without irq= it polls */
    td = mtouch_driver_init("stats=none,mmio=0x1c0f0000");
    assert(td && mmio_opened_at == 0x1c0f0000 && mmio_opened_irq == -1);
    touch(&td->q, 0, 1, 50, 60);
    syn(&td->q);
    push_pulse(PULSE_TICK);
    wait_packets(1);
    assert(packets[0].d[0].x == 50 && td->st.irq == -1);
    mtouch_driver_fini(td);
    npackets = 0;
    td = mtouch_driver_init("stats=none,mmio=0x1c0f0000,irq=45");
    assert(td && mmio_opened_irq == 45);
    while (__atomic_load_n(&td->st.irq, __ATOMIC_SEQ_CST) != 45)
        usleep(1000);
    mtouch_driver_fini(td);

    /* orientation options: swap, then invert, applied in get_coords */
    {
        struct vi_frame f;
        int32_t x, y;
        td = mtouch_driver_init("stats=none,swap_xy=1,invert_x=1");
        assert(td && got_params.width == 32768);
        memset(&f, 0, sizeof(f));
        f.nslots = 1;
        f.c[0].x = 100;
        f.c[0].y = 200;
        assert(get_coords(&f, 0, &x, &y, td) == 0);
        assert(x == 32767 - 200 && y == 100);
        td->swap_xy = 0; td->invert_x = 0; td->invert_y = 1;
        assert(get_coords(&f, 0, &x, &y, td) == 0 && x == 100 && y == 32767 - 200);
        mtouch_driver_fini(td);
    }

    /* fault=2: the driver must crash itself after the second frame */
    pid_t pid = fork();
    if (pid == 0) {
        signal(SIGSEGV, SIG_DFL);   /* let the crash be a crash, not a sanitizer report */
        struct tdev *t = mtouch_driver_init("stats=none,fault=2");
        for (int i = 0; i < 3; i++) {
            touch(&t->q, 0, i, i, i);
            syn(&t->q);
        }
        push_pulse(PULSE_IRQ);
        sleep(5);
        _exit(0);           /* not reached when fault injection works */
    }
    int status;
    waitpid(pid, &status, 0);
    assert(WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV);

    /* a reset that fails: the driver exits so the supervisor restarts mtouch */
    pid = fork();
    if (pid == 0) {
        signal(SIGABRT, SIG_DFL);
        reinit_fails = 1;
        mtouch_driver_init("stats=none");
        __atomic_store_n(&dev_status, VIRTIO_STATUS_NEEDS_RESET, __ATOMIC_SEQ_CST);
        push_pulse(PULSE_TICK);
        sleep(5);
        _exit(0);
    }
    waitpid(pid, &status, 0);
    assert(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);

    printf("test_driver: all checks passed (packets, optional axes, rate limit, reset recovery, fault injection)\n");
    return 0;
}

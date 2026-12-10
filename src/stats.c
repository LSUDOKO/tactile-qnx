#include "stats.h"
#include "log.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iofunc.h>
#include <sys/dispatch.h>

static struct tactile_stats *g_stats;

void stats_latency(struct tactile_stats *s, uint64_t ns)
{
    uint64_t us = ns / 1000;
    int b = 0;

    while (us > 1 && b < LAT_BUCKETS - 1) {
        us >>= 1;
        b++;
    }
    s->lat[b]++;
    s->lat_sum_ns += ns;
    if (ns > s->lat_max_ns)
        s->lat_max_ns = ns;
}

uint32_t stats_percentile_us(const struct tactile_stats *s, unsigned pct)
{
    uint64_t total = 0, seen = 0, want;

    for (int b = 0; b < LAT_BUCKETS; b++)
        total += s->lat[b];
    if (!total)
        return 0;
    want = (total * pct + 99) / 100;    /* round up: p99 of 10 samples is the 10th */
    for (int b = 0; b < LAT_BUCKETS; b++) {
        seen += s->lat[b];
        if (seen >= want)
            return 2u << b;
    }
    return 2u << (LAT_BUCKETS - 1);
}

int stats_command(struct tactile_stats *s, const char *cmd)
{
    while (*cmd == ' ')
        cmd++;
    if (strncmp(cmd, "reset", 5) != 0 || (cmd[5] != '\0' && cmd[5] != '\n' && cmd[5] != ' '))
        return -1;
    /* device identity, start time and the event-rate setting stay */
    s->irqs = s->polls = s->events = s->frames = s->coalesced = 0;
    s->max_down = 0;
    memset(s->lat, 0, sizeof(s->lat));
    s->lat_max_ns = s->lat_sum_ns = 0;
    return 0;
}

int stats_render(const struct tactile_stats *s, char *buf, int len)
{
    char rate[40] = "unlimited";
    int n;

    if (s->min_interval_us)
        snprintf(rate, sizeof(rate), "one frame per %u us", s->min_interval_us);
    n = snprintf(buf, len,
        "device      %s\n"
        "slots       %u\n"
        "surface     %u x %u\n"
        "irq         %d%s\n"
        "interrupts  %llu\n"
        "polls       %llu\n"
        "events      %llu\n"
        "frames      %llu\n"
        "ignored     %llu\n"
        "max_down    %u\n"
        "event_rate  %s\n"
        "coalesced   %llu\n"
        "resets      %u\n"
        "start_us    %llu\n"
        "latency_us  mean %.1f max %.1f  (pulse received -> mtouch_driver_process_packet() done)\n"
        "percentile  p50 < %u us, p99 < %u us\n",
        s->name, s->nslots, s->width, s->height,
        s->irq, s->irq < 0 ? " (polling)" : "",
        (unsigned long long)s->irqs, (unsigned long long)s->polls,
        (unsigned long long)s->events, (unsigned long long)s->frames,
        (unsigned long long)s->ignored, s->max_down,
        rate,
        (unsigned long long)s->coalesced, s->resets,
        (unsigned long long)(s->start_ns / 1000),
        s->frames ? s->lat_sum_ns / 1000.0 / s->frames : 0.0,
        s->lat_max_ns / 1000.0,
        stats_percentile_us(s, 50), stats_percentile_us(s, 99));
    for (int b = 0; b < LAT_BUCKETS && n < len; b++)
        if (s->lat[b])
            n += snprintf(buf + n, len - n, "  < %6u us  %llu\n",
                          2u << b, (unsigned long long)s->lat[b]);
    return n;
}

static int io_read(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb)
{
    char buf[2048];
    int status, n;
    size_t nbytes;

    if ((status = iofunc_read_verify(ctp, msg, ocb, NULL)) != EOK)
        return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE)
        return ENOSYS;
    n = stats_render(g_stats, buf, sizeof(buf));
    if (n > (int)sizeof(buf) - 1)
        n = sizeof(buf) - 1;
    if (ocb->offset >= n) {
        MsgReply(ctp->rcvid, 0, NULL, 0);
        return _RESMGR_NOREPLY;
    }
    nbytes = (size_t)(n - ocb->offset);
    if (nbytes > msg->i.nbytes)
        nbytes = msg->i.nbytes;
    MsgReply(ctp->rcvid, nbytes, buf + ocb->offset, nbytes);  /* buf is on our stack: reply now */
    ocb->offset += nbytes;
    return _RESMGR_NOREPLY;
}

/* echo reset > /dev/tactile/stats */
static int io_write(resmgr_context_t *ctp, io_write_t *msg, RESMGR_OCB_T *ocb)
{
    char cmd[32];
    int status;
    size_t nbytes;

    if ((status = iofunc_write_verify(ctp, msg, ocb, NULL)) != EOK)
        return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE)
        return ENOSYS;
    nbytes = _IO_WRITE_GET_NBYTES(msg);
    if (nbytes >= sizeof(cmd))
        return EINVAL;
    if (resmgr_msgget(ctp, cmd, nbytes, sizeof(msg->i)) == -1)
        return errno;
    cmd[nbytes] = '\0';
    if (stats_command(g_stats, cmd) != 0)
        return EINVAL;
    _IO_SET_WRITE_NBYTES(ctp, nbytes);
    return _RESMGR_NPARTS(0);
}

/*
 * Our own OCB allocation. This is required, not a nicety: the mtouch
 * executable defines iofunc_ocb_calloc() and iofunc_ocb_free() itself, for
 * its /dev/mtouch files, and those versions assume mtouch's own attribute
 * structure. A driver is a library in that process, so the default
 * allocation resolves to mtouch's functions and crashes on our attribute
 * (found with a core dump on QNX 8.0). Functions set in the mount structure
 * take precedence over the global ones.
 */
static IOFUNC_OCB_T *stats_ocb_calloc(resmgr_context_t *ctp, IOFUNC_ATTR_T *attr)
{
    (void)ctp;
    (void)attr;
    return calloc(1, sizeof(iofunc_ocb_t));
}

static void stats_ocb_free(IOFUNC_OCB_T *ocb)
{
    free(ocb);
}

static void *serve(void *arg)
{
    dispatch_t *dpp = arg;
    dispatch_context_t *ctp = dispatch_context_alloc(dpp);

    while (ctp && (ctp = dispatch_block(ctp)) != NULL)
        dispatch_handler(ctp);
    return NULL;
}

int stats_serve(struct tactile_stats *s, const char *path)
{
    static resmgr_connect_funcs_t cfuncs;
    static resmgr_io_funcs_t iofuncs;
    static iofunc_attr_t attr;
    static iofunc_funcs_t ocb_funcs = {
        .nfuncs = _IOFUNC_NFUNCS, .ocb_calloc = stats_ocb_calloc, .ocb_free = stats_ocb_free,
    };
    static iofunc_mount_t mount;
    dispatch_t *dpp;
    pthread_t tid;

    g_stats = s;
    if ((dpp = dispatch_create()) == NULL)
        return -1;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &cfuncs, _RESMGR_IO_NFUNCS, &iofuncs);
    iofuncs.read = io_read;
    iofuncs.write = io_write;
    iofunc_attr_init(&attr, S_IFREG | 0644, NULL, NULL);    /* only root may reset */
    mount.funcs = &ocb_funcs;
    attr.mount = &mount;
    if (resmgr_attach(dpp, NULL, path, _FTYPE_ANY, 0, &cfuncs, &iofuncs, &attr) == -1) {
        tactile_log(SLOG2_WARNING, "resmgr_attach(%s): %s", path, strerror(errno));
        dispatch_destroy(dpp);
        return -1;
    }
    if (pthread_create(&tid, NULL, serve, dpp) != EOK)
        return -1;
    pthread_setname_np(tid, "tactile-stats");
    pthread_detach(tid);
    return 0;
}

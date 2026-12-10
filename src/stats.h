/*
 * stats: driver counters and a latency histogram, served read-only at
 * /dev/tactile/stats by a small QNX resource manager.
 */
#ifndef TACTILE_STATS_H
#define TACTILE_STATS_H

#include <stdint.h>

#define LAT_BUCKETS 16      /* bucket i: [2^i, 2^(i+1)) microseconds; 0 is < 2 us */

struct tactile_stats {
    char     name[64];      /* device name from virtio config */
    uint32_t nslots, width, height;
    int      irq;           /* -1: polling only */
    uint64_t irqs, polls, events, frames, ignored;
    uint32_t max_down;
    uint64_t coalesced;     /* move frames merged by the event-rate limit */
    uint32_t min_interval_us;   /* current limit, 0 = off */
    uint64_t lat[LAT_BUCKETS];
    uint64_t lat_max_ns, lat_sum_ns;
    uint64_t start_ns;      /* mtouch_driver_init() entry to attach done */
};

void stats_latency(struct tactile_stats *s, uint64_t ns);

/* Print the stats as text; returns the length (like snprintf). */
int stats_render(const struct tactile_stats *s, char *buf, int len);

/* Start a thread serving path. Returns 0, or -1 (the driver runs on without it). */
int stats_serve(struct tactile_stats *s, const char *path);

#endif

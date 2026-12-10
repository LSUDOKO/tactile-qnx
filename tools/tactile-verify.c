/*
 * tactile-verify: read the touch events mtouch publishes and summarise them,
 * to check the whole QNX path (device -> driver -> mtouch) without a Screen app.
 *
 *   mtouch -r -c /data/tactile/etc/mtouch-tactile.conf &
 *   tactile-verify [-f /dev/mtouch/touch_display0] [-t seconds] [-q]
 *   tactile-verify -o session.json -s 1280x800      record a touch session
 *
 * Then play gestures from the host (host/gesture.py). On exit it prints one
 * line per finished gesture ("gesture: fingers=2 moves=40") and totals,
 * which tests/qnx/verify-gestures.sh compares with what was sent.
 *
 * With -o it also records what it sees as a gesture script: every frame of
 * the session with its timing, in the format host/gesture.py --play replays
 * into a QEMU guest. It reads mtouch's own event stream, so it records from
 * any touch driver: capture a session on a real panel, replay it in a VM.
 * -s is the size of the touch area as mtouch reports it (the display size
 * when scaling is on). Ctrl-C ends a recording cleanly.
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <input/event_types.h>

#define MAX_IDS 32
#define MAX_SLOTS 10        /* gesture scripts and QEMU's device have slots 0..9 */

static volatile sig_atomic_t stop;

static void on_signal(int sig)
{
    (void)sig;
    stop = 1;
}

/* ---- recording: the fingers that are down, written as one script frame ---- */

struct finger { int used; uint32_t id; int32_t x, y; };

struct recorder {
    FILE *out;
    unsigned w, h, nframes, ntimes;
    uint32_t *times;                /* ms since the first frame */
    struct finger f[MAX_SLOTS];
    int dirty;
};

static struct finger *rec_find(struct recorder *r, uint32_t id, int add)
{
    struct finger *spare = NULL;

    for (int i = 0; i < MAX_SLOTS; i++) {
        if (r->f[i].used && r->f[i].id == id)
            return &r->f[i];
        if (!r->f[i].used && !spare)
            spare = &r->f[i];       /* lowest free slot */
    }
    if (!add || !spare)
        return NULL;                /* an eleventh finger is not recorded */
    spare->used = 1;
    spare->id = id;
    return spare;
}

static double rec_frac(int32_t v, unsigned size)
{
    double f = size > 1 ? (double)v / (size - 1) : 0;

    return f < 0 ? 0 : f > 1 ? 1 : f;
}

static void rec_flush(struct recorder *r, uint32_t ms)
{
    int n = 0;

    if (!r->out || !r->dirty)
        return;
    r->dirty = 0;
    if (r->nframes == r->ntimes) {
        r->ntimes = r->ntimes ? r->ntimes * 2 : 256;
        r->times = realloc(r->times, r->ntimes * sizeof(*r->times));
        if (!r->times) {
            perror("tactile-verify");
            exit(1);
        }
    }
    r->times[r->nframes] = ms;
    fprintf(r->out, "%s\n {", r->nframes++ ? "," : "");
    for (int i = 0; i < MAX_SLOTS; i++)
        if (r->f[i].used)
            fprintf(r->out, "%s\"%d\": [%.5f, %.5f]", n++ ? ", " : "", i,
                    rec_frac(r->f[i].x, r->w), rec_frac(r->f[i].y, r->h));
    fputc('}', r->out);
}

static void rec_close(struct recorder *r)
{
    if (!r->out)
        return;
    fprintf(r->out, "\n], \"times\": [");
    for (unsigned i = 0; i < r->nframes; i++)
        fprintf(r->out, "%s%u", i ? ", " : "", r->times[i] - r->times[0]);
    fprintf(r->out, "]}\n");
    fclose(r->out);
    free(r->times);
}

int main(int argc, char **argv)
{
    const char *path = "/dev/mtouch/touch_display0";
    double seconds = 30;
    int quiet = 0, opt, fd;
    unsigned long touches = 0, moves = 0, releases = 0, gestures = 0;
    unsigned down = 0, peak = 0, gesture_moves = 0;
    unsigned char is_down[MAX_IDS] = { 0 };
    struct timespec start, now, idle = { 0, 2000000 };
    struct recorder rec = { 0 };
    const char *record = NULL;
    uint64_t batch = 0;             /* timestamp of the events in the open frame */

    while ((opt = getopt(argc, argv, "f:t:qo:s:")) != -1) {
        switch (opt) {
        case 'f': path = optarg; break;
        case 't': seconds = strtod(optarg, NULL); break;
        case 'q': quiet = 1; break;
        case 'o': record = optarg; break;
        case 's':
            if (sscanf(optarg, "%ux%u", &rec.w, &rec.h) != 2)
                rec.w = rec.h = 0;
            break;
        default:
            fprintf(stderr, "usage: %s [-f device] [-t seconds] [-q] [-o script.json -s WIDTHxHEIGHT]\n",
                    argv[0]);
            return 2;
        }
    }
    if (record) {
        if (rec.w < 2 || rec.h < 2) {
            fprintf(stderr, "tactile-verify: -o needs -s WIDTHxHEIGHT, the size of the touch area\n");
            return 2;
        }
        if (!(rec.out = fopen(record, "w"))) {
            fprintf(stderr, "tactile-verify: %s: %s\n", record, strerror(errno));
            return 1;
        }
        fprintf(rec.out, "{\"interval\": 0.016, \"frames\": [");
        signal(SIGINT, on_signal);
        signal(SIGTERM, on_signal);
    }
    if ((fd = open(path, O_RDONLY | O_NONBLOCK)) == -1) {
        fprintf(stderr, "tactile-verify: %s: %s (start mtouch with -r)\n", path, strerror(errno));
        return 1;
    }
    printf("tactile-verify: reading %s for %.0f s\n", path, seconds);
    fflush(stdout);
    clock_gettime(CLOCK_MONOTONIC, &start);
    /*
     * Read events in batches of up to 64, as mtouch itself does.
     *
     * Known limit, seen on QNX 8.0: in this raw file a packet with three or
     * more fingers shows the second finger's event again in place of the
     * later ones, although the driver reports every finger and Screen apps
     * receive them all (fingerpaint -v shows ids 0, 1, 2, ...). So the
     * counts of touches, moves and releases here are right, but ids and
     * positions beyond the second finger are not. Use fingerpaint -v to
     * check fingers; tests/qnx/verify-gestures.sh does.
     */
    mtouch_event_t batch_buf[64];
    ssize_t have = 0, at = 0;

    for (;;) {
        mtouch_event_t ev = { 0 };
        ssize_t n = 0;

        if (at >= have) {
            have = read(fd, batch_buf, sizeof(batch_buf));
            have = have > 0 ? have / (ssize_t)sizeof(ev) : 0;
            at = 0;
        }
        if (at < have) {
            ev = batch_buf[at++];
            n = sizeof(ev);
        }

        clock_gettime(CLOCK_MONOTONIC, &now);
        double elapsed = now.tv_sec - start.tv_sec + (now.tv_nsec - start.tv_nsec) / 1e9;
        uint32_t ms = (uint32_t)(elapsed * 1000);

        if (stop || elapsed > seconds)
            break;
        if (n != (ssize_t)sizeof(ev)) {
            rec_flush(&rec, ms);    /* nothing more for now: the frame is complete */
            nanosleep(&idle, NULL);
            continue;
        }
        if (ev.timestamp != batch)  /* events of one packet share a timestamp */
            rec_flush(&rec, ms);
        batch = ev.timestamp;
        unsigned id = ev.contact_id % MAX_IDS;
        struct finger *fg = rec_find(&rec, ev.contact_id, ev.event_type != INPUT_EVENT_MTOUCH_RELEASE);

        if (fg && ev.event_type == INPUT_EVENT_MTOUCH_RELEASE) {
            fg->used = 0;
            rec.dirty = 1;
        } else if (fg) {
            fg->x = ev.x;
            fg->y = ev.y;
            rec.dirty = 1;
        }
        switch (ev.event_type) {
        case INPUT_EVENT_MTOUCH_TOUCH:
            touches++;
            if (!is_down[id]) {
                is_down[id] = 1;
                if (++down > peak)
                    peak = down;
            }
            break;
        case INPUT_EVENT_MTOUCH_MOVE:
            moves++;
            gesture_moves++;
            break;
        case INPUT_EVENT_MTOUCH_RELEASE:
            releases++;
            if (is_down[id]) {
                is_down[id] = 0;
                down--;
            }
            break;
        default:
            continue;
        }
        if (!quiet)
            printf("%-7s id %2u  x %5d  y %5d  seq %u\n",
                   ev.event_type == INPUT_EVENT_MTOUCH_TOUCH ? "touch" :
                   ev.event_type == INPUT_EVENT_MTOUCH_MOVE ? "move" : "release",
                   ev.contact_id, ev.x, ev.y, ev.seq_id);
        if (ev.event_type == INPUT_EVENT_MTOUCH_RELEASE && down == 0) {
            gestures++;
            printf("gesture: fingers=%u moves=%u\n", peak, gesture_moves);
            peak = 0;
            gesture_moves = 0;
        }
        fflush(stdout);
    }
    rec_flush(&rec, rec.nframes ? rec.times[rec.nframes - 1] : 0);  /* times never go backwards */
    if (record)
        printf("recorded: %u frames to %s\n", rec.nframes, record);
    rec_close(&rec);
    printf("total: gestures=%lu touches=%lu moves=%lu releases=%lu\n",
           gestures, touches, moves, releases);
    close(fd);
    return gestures ? 0 : 1;
}

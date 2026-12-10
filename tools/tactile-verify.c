/*
 * tactile-verify: read the touch events mtouch publishes and summarise them,
 * to check the whole QNX path (device -> driver -> mtouch) without a Screen app.
 *
 *   mtouch -r -c /etc/system/config/mtouch-tactile.conf &
 *   tactile-verify [-f /dev/mtouch/touch_display0] [-t seconds] [-q]
 *
 * Then play gestures from the host (host/gesture.py). On exit it prints one
 * line per finished gesture ("gesture: fingers=2 frames=21 ...") and totals,
 * which tests/qnx/verify-gestures.sh compares with what was sent.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <input/event_types.h>

#define MAX_IDS 32

int main(int argc, char **argv)
{
    const char *path = "/dev/mtouch/touch_display0";
    double seconds = 30;
    int quiet = 0, opt, fd;
    unsigned long touches = 0, moves = 0, releases = 0, gestures = 0;
    unsigned down = 0, peak = 0, gesture_moves = 0;
    unsigned char is_down[MAX_IDS] = { 0 };
    struct timespec start, now, idle = { 0, 2000000 };

    while ((opt = getopt(argc, argv, "f:t:q")) != -1) {
        switch (opt) {
        case 'f': path = optarg; break;
        case 't': seconds = strtod(optarg, NULL); break;
        case 'q': quiet = 1; break;
        default:
            fprintf(stderr, "usage: %s [-f device] [-t seconds] [-q]\n", argv[0]);
            return 2;
        }
    }
    if ((fd = open(path, O_RDONLY | O_NONBLOCK)) == -1) {
        fprintf(stderr, "tactile-verify: %s: %s (start mtouch with -r)\n", path, strerror(errno));
        return 1;
    }
    printf("tactile-verify: reading %s for %.0f s\n", path, seconds);
    fflush(stdout);
    clock_gettime(CLOCK_MONOTONIC, &start);
    for (;;) {
        mtouch_event_t ev;
        ssize_t n = read(fd, &ev, sizeof(ev));

        clock_gettime(CLOCK_MONOTONIC, &now);
        if (now.tv_sec - start.tv_sec + (now.tv_nsec - start.tv_nsec) / 1e9 > seconds)
            break;
        if (n != (ssize_t)sizeof(ev)) {
            nanosleep(&idle, NULL);
            continue;
        }
        unsigned id = ev.contact_id % MAX_IDS;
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
    printf("total: gestures=%lu touches=%lu moves=%lu releases=%lu\n",
           gestures, touches, moves, releases);
    close(fd);
    return gestures ? 0 : 1;
}

/*
 * fingerpaint: a full-screen Screen app that draws one coloured trail per
 * finger, using SCREEN_EVENT_MTOUCH_* events from mtouch.
 * Put five fingers down at once to clear the canvas.
 *
 *   fingerpaint [-v]     (-v: print every touch event)
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <screen/screen.h>

#define MAX_IDS 16
#define BG      0xff101418u

static const uint32_t palette[MAX_IDS] = {
    0xffff5a5f, 0xff3ecf8e, 0xff4ea1ff, 0xffffc145, 0xffc77dff, 0xff00d1d1,
    0xffff8c42, 0xfff15bb5, 0xff9ef01a, 0xffe0e0e0, 0xffff5a5f, 0xff3ecf8e,
    0xff4ea1ff, 0xffffc145, 0xffc77dff, 0xff00d1d1,
};

static uint32_t *px;
static int stride_px, width, height;

struct finger { int down, x, y; };
static struct finger fingers[MAX_IDS];

static void dot(int cx, int cy, int r, uint32_t c)
{
    for (int y = cy - r; y <= cy + r; y++) {
        if (y < 0 || y >= height)
            continue;
        for (int x = cx - r; x <= cx + r; x++)
            if (x >= 0 && x < width && (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r)
                px[y * stride_px + x] = c;
    }
}

/* Thick line by stamping dots. */
static void stroke(int x0, int y0, int x1, int y1, uint32_t c)
{
    const int r = 6;
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int steps = (dx > dy ? dx : dy) / 2 + 1;

    for (int i = 0; i <= steps; i++)
        dot(x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps, r, c);
}

static void clear(void)
{
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            px[y * stride_px + x] = BG;
}

static int count_down(void)
{
    int n = 0;
    for (int i = 0; i < MAX_IDS; i++)
        n += fingers[i].down;
    return n;
}

int main(int argc, char **argv)
{
    screen_context_t ctx;
    screen_window_t win;
    screen_buffer_t buf;
    screen_event_t ev;
    int usage = SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE;
    int format = SCREEN_FORMAT_RGBX8888;
    int size[2], stride, verbose = argc > 1 && !strcmp(argv[1], "-v");
    unsigned long events = 0;
    time_t last = time(NULL);

    if (screen_create_context(&ctx, SCREEN_APPLICATION_CONTEXT) != 0) {
        perror("screen_create_context (is screen running?)");
        return 1;
    }
    screen_create_window(&win, ctx);
    screen_set_window_property_iv(win, SCREEN_PROPERTY_USAGE, &usage);
    screen_set_window_property_iv(win, SCREEN_PROPERTY_FORMAT, &format);
    if (screen_create_window_buffers(win, 1) != 0) {
        perror("screen_create_window_buffers");
        return 1;
    }
    screen_get_window_property_pv(win, SCREEN_PROPERTY_RENDER_BUFFERS, (void **)&buf);
    screen_get_window_property_iv(win, SCREEN_PROPERTY_BUFFER_SIZE, size);
    screen_get_buffer_property_pv(buf, SCREEN_PROPERTY_POINTER, (void **)&px);
    screen_get_buffer_property_iv(buf, SCREEN_PROPERTY_STRIDE, &stride);
    width = size[0];
    height = size[1];
    stride_px = stride / 4;
    clear();
    int full[4] = { 0, 0, width, height };
    screen_post_window(win, buf, 1, full, 0);
    printf("fingerpaint: %dx%d, touch with up to %d fingers; five fingers clear\n",
           width, height, MAX_IDS);
    fflush(stdout);

    /*
     * Draw every event that is waiting, then post once. Posting after each
     * event let the queue back up behind the post: with several fingers
     * moving every 16 ms, Screen merged moves and the app missed touches and
     * releases (seen on QNX 8.0 as stray lines between gestures).
     */
    int dirty = 0;
    uint64_t wait = ~0ull;

    screen_create_event(&ev);
    for (;;) {
        int type, id, pos[2];

        if (screen_get_event(ctx, ev, wait) != 0) {
            perror("fingerpaint: screen_get_event");
            break;
        }
        screen_get_event_property_iv(ev, SCREEN_PROPERTY_TYPE, &type);
        if (type == SCREEN_EVENT_NONE) {        /* queue empty: show the batch, then block */
            if (dirty)
                screen_post_window(win, buf, 1, full, 0);
            dirty = 0;
            wait = ~0ull;
            continue;
        }
        wait = 0;
        if (type == SCREEN_EVENT_CLOSE) {
            /*
             * A close event is not always about our window. When the touch
             * driver's process dies, Screen reports that its input device
             * closed; quitting on that would make the app die with the
             * driver (it did, on QNX 8.0, before this check).
             */
            int obj = -1;
            screen_window_t closed = NULL;

            screen_get_event_property_iv(ev, SCREEN_PROPERTY_OBJECT_TYPE, &obj);
            screen_get_event_property_pv(ev, SCREEN_PROPERTY_WINDOW, (void **)&closed);
            if (obj == SCREEN_OBJECT_TYPE_WINDOW && closed == win)
                break;
            if (verbose) {
                printf("close event for object type %d: not our window, carrying on\n", obj);
                fflush(stdout);
            }
            /* fingers that were down will never be released by the dead driver */
            memset(fingers, 0, sizeof(fingers));
            continue;
        }
        if (type != SCREEN_EVENT_MTOUCH_TOUCH && type != SCREEN_EVENT_MTOUCH_MOVE &&
            type != SCREEN_EVENT_MTOUCH_RELEASE) {
            if (verbose) {
                printf("event type %d\n", type);
                fflush(stdout);
            }
            continue;
        }
        screen_get_event_property_iv(ev, SCREEN_PROPERTY_TOUCH_ID, &id);
        screen_get_event_property_iv(ev, SCREEN_PROPERTY_POSITION, pos);
        id = ((id % MAX_IDS) + MAX_IDS) % MAX_IDS;
        events++;
        if (verbose) {
            printf("%s id %d at %d,%d\n",
                   type == SCREEN_EVENT_MTOUCH_TOUCH ? "touch  " :
                   type == SCREEN_EVENT_MTOUCH_MOVE ? "move   " : "release", id, pos[0], pos[1]);
            fflush(stdout);     /* so the lines survive a redirect to a file */
        }

        struct finger *f = &fingers[id];
        if (type == SCREEN_EVENT_MTOUCH_RELEASE) {
            f->down = 0;
            continue;
        }
        if (type == SCREEN_EVENT_MTOUCH_TOUCH || !f->down) {
            f->down = 1;
            f->x = pos[0];
            f->y = pos[1];
            if (count_down() >= 5) {
                clear();
                dirty = 1;
                continue;
            }
        }
        stroke(f->x, f->y, pos[0], pos[1], palette[id]);
        f->x = pos[0];
        f->y = pos[1];
        dirty = 1;

        if (time(NULL) != last) {
            last = time(NULL);
            printf("fingerpaint: %lu touch events, %d fingers down\n", events, count_down());
            fflush(stdout);
        }
    }
    screen_destroy_event(ev);
    screen_destroy_window(win);
    screen_destroy_context(ctx);
    return 0;
}

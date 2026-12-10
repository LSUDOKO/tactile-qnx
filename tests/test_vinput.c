/* Host test for src/vinput.c. Build and run: make test */
#include "../src/vinput.h"

#include <assert.h>
#include <stdio.h>

static int feed(struct vi_parser *p, uint16_t type, uint16_t code, int32_t value)
{
    struct virtio_input_event ev = { type, code, (uint32_t)value };
    return vi_parser_feed(p, &ev);
}

static int syn(struct vi_parser *p) { return feed(p, EV_SYN, SYN_REPORT, 0); }

/* The exact sequence QEMU's virtio-multitouch sends for a finger going down. */
static void touch(struct vi_parser *p, int slot, int id, int x, int y)
{
    feed(p, EV_ABS, ABS_MT_SLOT, slot);
    feed(p, EV_ABS, ABS_MT_TRACKING_ID, id);
    feed(p, EV_ABS, ABS_MT_POSITION_X, x);
    feed(p, EV_ABS, ABS_MT_POSITION_Y, y);
}

static void lift(struct vi_parser *p, int slot)
{
    feed(p, EV_ABS, ABS_MT_SLOT, slot);
    feed(p, EV_ABS, ABS_MT_TRACKING_ID, -1);
}

int main(void)
{
    struct vi_parser p;

    /* single tap */
    vi_parser_init(&p, 10);
    touch(&p, 0, 0, 100, 200);
    assert(syn(&p) == 1);
    assert(p.frame.down_count == 1);
    assert(p.frame.c[0].down && p.frame.c[0].x == 100 && p.frame.c[0].y == 200);
    lift(&p, 0);
    assert(syn(&p) == 1);
    assert(p.frame.down_count == 0);
    assert(p.frame.c[0].id == 0);   /* id kept so mtouch can report its release */

    /* an empty SYN_REPORT is not a new frame */
    assert(syn(&p) == 0);
    feed(&p, EV_KEY, BTN_TOUCH, 1);
    assert(syn(&p) == 0);

    /* two fingers in one frame, then one moves, then both lift */
    vi_parser_init(&p, 10);
    touch(&p, 0, 0, 10, 10);
    touch(&p, 1, 1, 30000, 20000);
    assert(syn(&p) == 1 && p.frame.down_count == 2);
    feed(&p, EV_ABS, ABS_MT_SLOT, 1);
    feed(&p, EV_ABS, ABS_MT_POSITION_X, 29000);
    assert(syn(&p) == 1);
    assert(p.frame.c[1].x == 29000 && p.frame.c[1].y == 20000);
    assert(p.frame.c[0].x == 10 && p.frame.down_count == 2);
    lift(&p, 0);
    lift(&p, 1);
    assert(syn(&p) == 1 && p.frame.down_count == 0);

    /* protocol B: events before any ABS_MT_SLOT go to slot 0 */
    vi_parser_init(&p, 10);
    feed(&p, EV_ABS, ABS_MT_TRACKING_ID, 7);
    feed(&p, EV_ABS, ABS_MT_POSITION_X, 5);
    assert(syn(&p) == 1 && p.frame.c[0].id == 7 && p.frame.c[0].x == 5);

    /* a slot past the device's range is ignored, not written out of bounds */
    vi_parser_init(&p, 2);
    touch(&p, 5, 5, 1, 1);
    assert(syn(&p) == 0);
    assert(p.ignored == 3);
    touch(&p, 1, 1, 2, 2);  /* the next valid slot works again */
    assert(syn(&p) == 1 && p.frame.down_count == 1);

    /* nslots is clamped */
    vi_parser_init(&p, 999);
    assert(p.frame.nslots == VI_MAX_SLOTS);
    vi_parser_init(&p, 0);
    assert(p.frame.nslots == 1);

    /* ten fingers, QEMU's maximum */
    vi_parser_init(&p, 10);
    for (int i = 0; i < 10; i++)
        touch(&p, i, i, i * 100, i * 50);
    assert(syn(&p) == 1 && p.frame.down_count == 10);

    /* optional axes: pressure, contact size and orientation land in the slot */
    {
        struct vi_frame before;
        vi_parser_init(&p, 4);
        touch(&p, 2, 9, 10, 20);
        feed(&p, EV_ABS, ABS_MT_PRESSURE, 77);
        feed(&p, EV_ABS, ABS_MT_TOUCH_MAJOR, 30);
        feed(&p, EV_ABS, ABS_MT_TOUCH_MINOR, 12);
        feed(&p, EV_ABS, ABS_MT_ORIENTATION, -5);
        assert(syn(&p) == 1 && p.ignored == 0 && p.frame.seq == 1);
        assert(p.frame.c[2].pressure == 77 && p.frame.c[2].major == 30);
        assert(p.frame.c[2].minor == 12 && p.frame.c[2].orientation == -5);

        /* a pressure change alone is a frame, and it is a "move" */
        before = p.frame;
        feed(&p, EV_ABS, ABS_MT_PRESSURE, 90);
        assert(syn(&p) == 1 && p.frame.seq == 2);
        assert(vi_same_contacts(&before, &p.frame));

        /* a second finger, a lift, or a new id in the same slot is not a move */
        touch(&p, 0, 10, 1, 1);
        assert(syn(&p) == 1 && !vi_same_contacts(&before, &p.frame));
        before = p.frame;
        lift(&p, 0);
        assert(syn(&p) == 1 && !vi_same_contacts(&before, &p.frame));
        before = p.frame;
        feed(&p, EV_ABS, ABS_MT_SLOT, 2);
        feed(&p, EV_ABS, ABS_MT_TRACKING_ID, 11);
        assert(syn(&p) == 1 && !vi_same_contacts(&before, &p.frame));
    }

    /* device reset: every finger is lifted once, in one frame */
    vi_parser_init(&p, 4);
    touch(&p, 0, 1, 5, 5);
    touch(&p, 3, 2, 6, 6);
    assert(syn(&p) == 1 && p.frame.down_count == 2);
    assert(vi_parser_release_all(&p) == 1);
    assert(p.frame.down_count == 0 && !p.frame.c[0].down && !p.frame.c[3].down && p.frame.seq == 2);
    assert(vi_parser_release_all(&p) == 0);     /* nothing left to lift */
    touch(&p, 0, 3, 9, 9);                      /* and the parser carries on */
    assert(syn(&p) == 1 && p.frame.down_count == 1 && p.frame.seq == 3);

    printf("test_vinput: all checks passed (%u events, %u frames)\n", p.events, p.frames);
    return 0;
}

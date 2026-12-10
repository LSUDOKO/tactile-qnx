#include "vinput.h"

#include <string.h>

void vi_parser_init(struct vi_parser *p, unsigned nslots)
{
    memset(p, 0, sizeof(*p));
    if (nslots < 1)
        nslots = 1;
    if (nslots > VI_MAX_SLOTS)
        nslots = VI_MAX_SLOTS;
    p->frame.nslots = (uint8_t)nslots;
    for (unsigned i = 0; i < nslots; i++)
        p->frame.c[i].id = i;   /* unique ids even for slots never touched */
    p->slot = 0;    /* protocol B starts in slot 0 */
}

static void count_down(struct vi_frame *f)
{
    uint8_t n = 0;
    for (unsigned i = 0; i < f->nslots; i++)
        n += f->c[i].down;
    f->down_count = n;
}

int vi_parser_feed(struct vi_parser *p, const struct virtio_input_event *ev)
{
    struct vi_contact *c;

    p->events++;
    if (ev->type == EV_SYN && ev->code == SYN_REPORT) {
        if (!p->dirty)
            return 0;
        p->dirty = 0;
        count_down(&p->frame);
        p->frames++;
        return 1;
    }
    if (ev->type != EV_ABS) {
        p->ignored++;   /* BTN_TOUCH and the like: slots already say it all */
        return 0;
    }
    if (ev->code == ABS_MT_SLOT) {
        p->slot = ev->value < p->frame.nslots ? (int)ev->value : -1;
        return 0;
    }
    if (p->slot < 0) {
        p->ignored++;   /* data for a slot we do not track */
        return 0;
    }
    c = &p->frame.c[p->slot];
    switch (ev->code) {
    case ABS_MT_TRACKING_ID:
        if ((int32_t)ev->value == -1) {
            c->down = 0;        /* keep the id: mtouch sees this id go up */
        } else {
            c->id = ev->value;
            c->down = 1;
        }
        break;
    case ABS_MT_POSITION_X:
        c->x = (int32_t)ev->value;
        break;
    case ABS_MT_POSITION_Y:
        c->y = (int32_t)ev->value;
        break;
    default:
        p->ignored++;
        return 0;
    }
    p->dirty = 1;
    return 0;
}

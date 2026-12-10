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

uint8_t vi_cfg_read(volatile uint8_t *cfg, uint8_t select, uint8_t subsel, void *out, uint8_t outlen)
{
    uint8_t size;

    cfg[0] = select;
    cfg[1] = subsel;
    size = cfg[2];
    for (uint8_t i = 0; i < outlen && i < size; i++)
        ((uint8_t *)out)[i] = cfg[8 + i];
    return size;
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
        p->frame.seq = p->frames;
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
    case ABS_MT_PRESSURE:
        c->pressure = (int32_t)ev->value;
        break;
    case ABS_MT_TOUCH_MAJOR:
        c->major = (int32_t)ev->value;
        break;
    case ABS_MT_TOUCH_MINOR:
        c->minor = (int32_t)ev->value;
        break;
    case ABS_MT_ORIENTATION:
        c->orientation = (int32_t)ev->value;
        break;
    default:
        p->ignored++;
        return 0;
    }
    p->dirty = 1;
    return 0;
}

int vi_same_contacts(const struct vi_frame *a, const struct vi_frame *b)
{
    if (a->nslots != b->nslots)
        return 0;
    for (unsigned i = 0; i < a->nslots; i++) {
        if (a->c[i].down != b->c[i].down)
            return 0;
        if (a->c[i].down && a->c[i].id != b->c[i].id)
            return 0;   /* lifted and put down again between two frames */
    }
    return 1;
}

int vi_parser_release_all(struct vi_parser *p)
{
    int was_down = 0;

    for (unsigned i = 0; i < p->frame.nslots; i++) {
        was_down |= p->frame.c[i].down;
        p->frame.c[i].down = 0;
    }
    p->slot = 0;
    p->dirty = 0;
    if (!was_down)
        return 0;
    p->frame.down_count = 0;
    p->frame.seq = ++p->frames;
    return 1;
}

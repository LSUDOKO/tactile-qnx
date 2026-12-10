/*
 * vinput: virtio-input event stream -> multitouch contact frames.
 *
 * virtio-input carries Linux evdev events (virtio spec 1.2, section 5.8).
 * A multitouch device uses evdev "protocol B": the device selects a slot
 * (ABS_MT_SLOT), then sends the slot's tracking id and position, and ends
 * the frame with SYN_REPORT. A tracking id of -1 means the finger lifted.
 *
 * Portable C: no QNX headers, so it is unit-tested on any host.
 */
#ifndef TACTILE_VINPUT_H
#define TACTILE_VINPUT_H

#include <stdint.h>

/* evdev codes used here (linux/input-event-codes.h) */
#define EV_SYN              0x00
#define EV_KEY              0x01
#define EV_ABS              0x03
#define SYN_REPORT          0
#define BTN_TOUCH           0x14a
#define ABS_MT_SLOT         0x2f
#define ABS_MT_TOUCH_MAJOR  0x30    /* long axis of the contact ellipse */
#define ABS_MT_TOUCH_MINOR  0x31    /* short axis; equals major when absent */
#define ABS_MT_ORIENTATION  0x34
#define ABS_MT_POSITION_X   0x35
#define ABS_MT_POSITION_Y   0x36
#define ABS_MT_TRACKING_ID  0x39
#define ABS_MT_PRESSURE     0x3a

/* virtio-input device config selectors (virtio spec 5.8.4) */
#define VIRTIO_INPUT_CFG_ID_NAME    0x01
#define VIRTIO_INPUT_CFG_EV_BITS    0x11
#define VIRTIO_INPUT_CFG_ABS_INFO   0x12

#define VI_MAX_SLOTS 16

/* One event as it sits in a virtqueue buffer (little endian). */
struct virtio_input_event {
    uint16_t type;
    uint16_t code;
    uint32_t value;
};

struct virtio_input_absinfo {
    uint32_t min, max, fuzz, flat, res;
};

struct vi_contact {
    int32_t  x, y;          /* raw device units */
    uint32_t id;            /* last tracking id seen in this slot */
    int32_t  pressure;      /* optional axes: 0 until the device sends them */
    int32_t  major, minor;
    int32_t  orientation;
    uint8_t  down;          /* 1 = finger on the surface */
};

/* A frame: the state of every slot after one SYN_REPORT. */
struct vi_frame {
    struct vi_contact c[VI_MAX_SLOTS];
    uint8_t  nslots;        /* slots the device reports (max_touchpoints) */
    uint8_t  down_count;
    uint32_t seq;           /* frame number, starts at 1 (for logs and tools) */
};

struct vi_parser {
    struct vi_frame frame;  /* state being built */
    int      slot;          /* current slot, -1 if out of range */
    uint8_t  dirty;         /* something changed since the last frame */
    uint32_t events, frames, ignored;
};

void vi_parser_init(struct vi_parser *p, unsigned nslots);

/*
 * Read one item of the virtio-input device config (virtio spec 5.8.5): write
 * select and subsel, then read the size and that many bytes. cfg points at
 * the device config registers, on either transport. Returns the size field;
 * 0 means the device has no such item.
 */
uint8_t vi_cfg_read(volatile uint8_t *cfg, uint8_t select, uint8_t subsel, void *out, uint8_t outlen);

/*
 * Feed one event. Returns 1 when a frame is complete (a SYN_REPORT after
 * a change); the frame is then in p->frame, ready to hand to mtouch.
 */
int vi_parser_feed(struct vi_parser *p, const struct virtio_input_event *ev);

/*
 * Lift every finger, as after a device reset: the device has forgotten its
 * contacts and will never send their release. Returns 1 if any finger was
 * down, with the all-up frame in p->frame.
 */
int vi_parser_release_all(struct vi_parser *p);

/*
 * 1 if both frames have the same fingers down (same slots, same tracking ids),
 * so they differ only in position or the optional axes. Such a frame is a
 * "move" and may be merged with the next one when the event rate is limited.
 */
int vi_same_contacts(const struct vi_frame *a, const struct vi_frame *b);

#endif

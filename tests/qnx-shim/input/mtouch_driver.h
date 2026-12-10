#ifndef QNX_SHIM_MTOUCH_DRIVER_H
#define QNX_SHIM_MTOUCH_DRIVER_H
#include <stdint.h>

#define MTOUCH_CAPABILITIES_CONTACT_ID    (1 << 0)
#define MTOUCH_CAPABILITIES_COORDS        (1 << 1)
#define MTOUCH_CAPABILITIES_CONTACT_COUNT (1 << 2)
#define MTOUCH_CAPABILITIES_WIDTH         (1 << 3)
#define MTOUCH_CAPABILITIES_HEIGHT        (1 << 4)
#define MTOUCH_CAPABILITIES_ORIENTATION   (1 << 5)
#define MTOUCH_CAPABILITIES_PRESSURE      (1 << 6)
#define MTOUCH_CAPABILITIES_RATE_SET      (1 << 7)
#define MTOUCH_CAPABILITIES_SEQ_ID        (1 << 8)
#define MTOUCH_CAPABILITIES_CONTACT_TYPE  (1 << 9)

struct mtouch_device;

typedef struct mtouch_driver_params {
    uint32_t capabilities;
    uint32_t flags;
    uint8_t  max_touchpoints;
    uint32_t width;
    uint32_t height;
} mtouch_driver_params_t;

typedef struct mtouch_driver_funcs_t {
    int (*get_contact_id)(void *packet, uint8_t digit_idx, uint32_t *contact_id, void *arg);
    int (*is_contact_down)(void *packet, uint8_t digit_idx, int *valid, void *arg);
    int (*get_coords)(void *packet, uint8_t digit_idx, int32_t *x, int32_t *y, void *arg);
    int (*get_down_count)(void *packet, uint32_t *down_count, void *arg);
    int (*get_touch_width)(void *packet, uint8_t digit_idx, uint32_t *touch_width, void *arg);
    int (*get_touch_height)(void *packet, uint8_t digit_idx, uint32_t *touch_height, void *arg);
    int (*get_touch_orientation)(void *packet, uint8_t digit_idx, uint32_t *touch_orientation, void *arg);
    int (*get_touch_pressure)(void *packet, uint8_t digit_idx, uint32_t *touch_pressure, void *arg);
    void (*get_seq_id)(void *packet, uint32_t *seq_id, void *arg);
    int (*get_contact_type)(void *packet, uint8_t digit_idx, uint32_t *contact_type, void *arg);
    int (*get_select)(void *packet, uint8_t digit_idx, uint32_t *select, void *arg);
    int (*set_event_rate)(void *dev, uint32_t min_event_interval);
} mtouch_driver_funcs_t;

struct mtouch_device *mtouch_driver_attach(mtouch_driver_params_t *params, mtouch_driver_funcs_t *funcs);
void mtouch_driver_detach(struct mtouch_device *device);
void mtouch_driver_process_packet(struct mtouch_device *device, void *packet, void *arg, unsigned int flags);
#endif

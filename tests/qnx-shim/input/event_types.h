#ifndef QNX_SHIM_EVENT_TYPES_H
#define QNX_SHIM_EVENT_TYPES_H
#include <stdint.h>
typedef enum {
    INPUT_EVENT_MTOUCH_TOUCH = 100,
    INPUT_EVENT_MTOUCH_MOVE,
    INPUT_EVENT_MTOUCH_RELEASE,
} input_event_e;
typedef struct mtouch_event {
    input_event_e event_type;
    uint64_t timestamp;
    uint32_t seq_id;
    uint32_t contact_id;
    int32_t x;
    int32_t y;
    uint32_t width;
    uint32_t height;
    uint32_t orientation;
    uint32_t pressure;
    uint32_t contact_type;
    uint32_t select;
} mtouch_event_t;
#endif

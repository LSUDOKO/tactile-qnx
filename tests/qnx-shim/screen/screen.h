#ifndef QNX_SHIM_SCREEN_H
#define QNX_SHIM_SCREEN_H
typedef struct _screen_context *screen_context_t;
typedef struct _screen_window  *screen_window_t;
typedef struct _screen_buffer  *screen_buffer_t;
typedef struct _screen_event   *screen_event_t;

enum { SCREEN_APPLICATION_CONTEXT = 0 };
enum { SCREEN_USAGE_WRITE = 1 << 2, SCREEN_USAGE_NATIVE = 1 << 3 };
enum { SCREEN_FORMAT_RGBX8888 = 8 };
enum {
    SCREEN_PROPERTY_USAGE, SCREEN_PROPERTY_FORMAT, SCREEN_PROPERTY_RENDER_BUFFERS,
    SCREEN_PROPERTY_BUFFER_SIZE, SCREEN_PROPERTY_POINTER, SCREEN_PROPERTY_STRIDE,
    SCREEN_PROPERTY_TYPE, SCREEN_PROPERTY_TOUCH_ID, SCREEN_PROPERTY_POSITION,
    SCREEN_PROPERTY_WINDOW, SCREEN_PROPERTY_OBJECT_TYPE,
};
enum {
    SCREEN_EVENT_NONE = 0, SCREEN_EVENT_CLOSE = 4, SCREEN_EVENT_MTOUCH_TOUCH = 100,
    SCREEN_EVENT_MTOUCH_MOVE = 101, SCREEN_EVENT_MTOUCH_RELEASE = 102,
};

int screen_create_context(screen_context_t *pctx, int flags);
int screen_destroy_context(screen_context_t ctx);
int screen_create_window(screen_window_t *pwin, screen_context_t ctx);
int screen_destroy_window(screen_window_t win);
int screen_create_window_buffers(screen_window_t win, int count);
int screen_set_window_property_iv(screen_window_t win, int pname, const int *param);
int screen_get_window_property_iv(screen_window_t win, int pname, int *param);
int screen_get_window_property_pv(screen_window_t win, int pname, void **param);
int screen_get_buffer_property_iv(screen_buffer_t buf, int pname, int *param);
int screen_get_buffer_property_pv(screen_buffer_t buf, int pname, void **param);
int screen_post_window(screen_window_t win, screen_buffer_t buf, int count, const int *dirty_rects, int flags);
int screen_create_event(screen_event_t *pev);
int screen_destroy_event(screen_event_t ev);
int screen_get_event(screen_context_t ctx, screen_event_t ev, unsigned long long timeout);
int screen_get_event_property_iv(screen_event_t ev, int pname, int *param);
int screen_get_event_property_pv(screen_event_t ev, int pname, void **param);
enum { SCREEN_OBJECT_TYPE_DEVICE = 3, SCREEN_OBJECT_TYPE_WINDOW = 8 };
#endif

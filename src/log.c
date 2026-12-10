#include "log.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

/* NULL: the process default buffer, which is mtouch's own when it has one. */
static slog2_buffer_t g_buf;
static int g_verbose, g_tried;

/* Only when the process has no usable buffer: register a set named "tactile". */
static void register_own(void)
{
    slog2_buffer_set_config_t cfg = { 0 };
    slog2_buffer_t handles[1];

    cfg.num_buffers = 1;
    cfg.buffer_set_name = "tactile";
    cfg.verbosity_level = g_verbose ? SLOG2_DEBUG1 : SLOG2_INFO;
    cfg.buffer_config[0].buffer_name = "driver";
    cfg.buffer_config[0].num_pages = 4;     /* 16 KiB ring */
    if (slog2_register(&cfg, handles, 0) == 0)
        g_buf = handles[0];
}

void tactile_log_init(int verbose)
{
    g_verbose = verbose;
}

/*
 * The driver is a library inside mtouch, so it must not disturb mtouch's own
 * slogger2 setup. Order: mtouch's default buffer; else our own buffer set,
 * registered once on first need; else stderr.
 */
void tactile_log(int severity, const char *fmt, ...)
{
    char msg[256];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    if (slog2f(g_buf, 0, (uint8_t)severity, g_buf ? "%s" : "tactile: %s", msg) == 0)
        return;
    if (!g_tried) {
        g_tried = 1;
        register_own();
        if (g_buf && slog2f(g_buf, 0, (uint8_t)severity, "%s", msg) == 0)
            return;
    }
    fprintf(stderr, "tactile: %s\n", msg);
}

#include "log.h"

#include <stdarg.h>
#include <stdio.h>

/* NULL until we own a buffer set: slog2f() then uses the process default. */
static slog2_buffer_t g_buf;

void tactile_log_init(int verbose)
{
    slog2_buffer_set_config_t cfg = { 0 };
    slog2_buffer_t handles[1];

    cfg.num_buffers = 1;
    cfg.buffer_set_name = "tactile";
    cfg.verbosity_level = verbose ? SLOG2_DEBUG1 : SLOG2_INFO;
    cfg.buffer_config[0].buffer_name = "driver";
    cfg.buffer_config[0].num_pages = 4;     /* 16 KiB ring */
    /*
     * The driver is a library inside mtouch. If mtouch already registered a
     * buffer set this fails, and we log to its default buffer instead.
     */
    if (slog2_register(&cfg, handles, 0) == 0)
        g_buf = handles[0];
}

void tactile_log(int severity, const char *fmt, ...)
{
    char msg[256];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    if (slog2f(g_buf, 0, (uint8_t)severity, "%s", msg) == -1)
        fprintf(stderr, "tactile: %s\n", msg);
}

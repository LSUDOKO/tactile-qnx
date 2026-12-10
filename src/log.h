/*
 * log: driver messages go to slogger2, the QNX system logger, so they show
 * up in `slog2info`. They use mtouch's default buffer when it has one (each
 * line then starts with "tactile: "), otherwise a buffer set named "tactile".
 * If slogger2 refuses (not running, or the security policy denies it) the
 * message goes to stderr instead.
 */
#ifndef TACTILE_LOG_H
#define TACTILE_LOG_H

#include <sys/slog2.h>

/* verbose: also keep SLOG2_DEBUG1 lines (one per touch frame). */
void tactile_log_init(int verbose);

void tactile_log(int severity, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

#endif

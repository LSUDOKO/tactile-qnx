#ifndef QNX_SHIM_SYSPAGE_H
#define QNX_SHIM_SYSPAGE_H
#include <stdint.h>
struct qtime_entry { uint64_t cycles_per_sec; };
struct qtime_entry *__shim_qtime(void);
#define SYSPAGE_ENTRY(name) __shim_##name()
#endif

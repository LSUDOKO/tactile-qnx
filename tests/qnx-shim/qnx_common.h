/* Shared by the shim headers: types and constants QNX puts in several places. */
#ifndef QNX_SHIM_COMMON_H
#define QNX_SHIM_COMMON_H
#include <stdint.h>
#include <sys/types.h>
#ifndef EOK
#define EOK 0
#endif
typedef int int_t;
typedef unsigned uint_t;
typedef long rcvid_t;
#endif

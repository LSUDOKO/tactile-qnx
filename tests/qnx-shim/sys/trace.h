/* Stand-in for <sys/trace.h>, from the QNX 8.0 C Library Reference (trace_logi()). */
#ifndef QNX_SHIM_TRACE_H
#define QNX_SHIM_TRACE_H
#define _NTO_TRACE_USERFIRST 0
#define _NTO_TRACE_USERLAST  0x3ff
int trace_logi(int code, unsigned d1, unsigned d2);
#endif

#ifndef QNX_SHIM_DISPATCH_H
#define QNX_SHIM_DISPATCH_H
#include <sys/iofunc.h>
typedef struct _dispatch dispatch_t;
typedef struct _dispatch_context dispatch_context_t;
typedef struct _resmgr_attr resmgr_attr_t;
enum _file_type { _FTYPE_ANY = 0 };
dispatch_t *dispatch_create(void);
int dispatch_destroy(dispatch_t *dpp);
dispatch_context_t *dispatch_context_alloc(dispatch_t *dpp);
dispatch_context_t *dispatch_block(dispatch_context_t *ctp);
int dispatch_handler(dispatch_context_t *ctp);
int resmgr_attach(dispatch_t *dpp, resmgr_attr_t *attr, const char *path,
                  enum _file_type file_type, unsigned flags,
                  const resmgr_connect_funcs_t *connect_funcs,
                  const resmgr_io_funcs_t *io_funcs, void *handle);
#endif

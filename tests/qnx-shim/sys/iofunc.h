#ifndef QNX_SHIM_IOFUNC_H
#define QNX_SHIM_IOFUNC_H
#include "../qnx_common.h"
#include <sys/stat.h>
#include <sys/neutrino.h>

typedef struct _resmgr_context { rcvid_t rcvid; } resmgr_context_t;
struct _iofunc_attr;
struct _iofunc_ocb;
#define IOFUNC_ATTR_T struct _iofunc_attr
#define IOFUNC_OCB_T  struct _iofunc_ocb
typedef struct _iofunc_funcs {
    unsigned nfuncs;
    IOFUNC_OCB_T *(*ocb_calloc)(resmgr_context_t *ctp, IOFUNC_ATTR_T *attr);
    void (*ocb_free)(IOFUNC_OCB_T *ocb);
    int (*attr_lock)(IOFUNC_ATTR_T *attr);
    int (*attr_unlock)(IOFUNC_ATTR_T *attr);
} iofunc_funcs_t;
#define _IOFUNC_NFUNCS ((sizeof(iofunc_funcs_t) - sizeof(unsigned)) / sizeof(void *))
typedef struct _iofunc_mount { uint32_t flags; uint32_t conf; iofunc_funcs_t *funcs; } iofunc_mount_t;
typedef struct _iofunc_attr { iofunc_mount_t *mount; mode_t mode; } iofunc_attr_t;
typedef struct _iofunc_ocb { iofunc_attr_t *attr; off64_t offset; } iofunc_ocb_t;
#define RESMGR_OCB_T iofunc_ocb_t

struct _io_read { uint32_t nbytes; uint32_t xtype; };
typedef union { struct _io_read i; } io_read_t;
struct _io_write { uint32_t nbytes; uint32_t xtype; };
typedef union { struct _io_write i; } io_write_t;
#define _IO_WRITE_GET_NBYTES(msg) ((size_t)(msg)->i.nbytes)
#define _IO_SET_WRITE_NBYTES(ctp, n) ((void)(ctp), (void)(n))
#define _RESMGR_NPARTS(n) (-(n))
#define _IO_XTYPE_MASK 0xff
#define _IO_XTYPE_NONE 0
#define _RESMGR_NOREPLY (-1)
#define _RESMGR_CONNECT_NFUNCS 8
#define _RESMGR_IO_NFUNCS 28

typedef struct { unsigned nfuncs; } resmgr_connect_funcs_t;
typedef struct {
    unsigned nfuncs;
    int (*read)(resmgr_context_t *, io_read_t *, RESMGR_OCB_T *);
    int (*write)(resmgr_context_t *, io_write_t *, RESMGR_OCB_T *);
} resmgr_io_funcs_t;

int  iofunc_read_verify(resmgr_context_t *ctp, io_read_t *msg, iofunc_ocb_t *ocb, int *nonblock);
int  iofunc_write_verify(resmgr_context_t *ctp, io_write_t *msg, iofunc_ocb_t *ocb, int *nonblock);
ssize_t resmgr_msgget(resmgr_context_t *ctp, void *msg, size_t size, size_t offset);
void iofunc_func_init(unsigned nconnect, resmgr_connect_funcs_t *connect,
                      unsigned nio, resmgr_io_funcs_t *io);
void iofunc_attr_init(iofunc_attr_t *attr, mode_t mode, iofunc_attr_t *dattr, void *info);
#endif

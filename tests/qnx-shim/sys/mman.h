#ifndef QNX_SHIM_MMAN_H
#define QNX_SHIM_MMAN_H
#include_next <sys/mman.h>
#include "../qnx_common.h"
#define PROT_NOCACHE 0x0800
#define MAP_PHYS     0x10000
#define NOFD         (-1)
void *mmap_device_memory(void *addr, size_t len, int prot, int flags, uint64_t physical);
int   munmap_device_memory(void *addr, size_t len);
int   mem_offset64(const void *addr, int fd, size_t length, off64_t *offset, size_t *contig_len);
#endif

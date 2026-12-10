#include "osdep.h"

#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>

void *tactile_map_device(uint64_t phys, size_t len)
{
    void *p = mmap_device_memory(NULL, len, PROT_READ | PROT_WRITE | PROT_NOCACHE, 0, phys);

    return p == MAP_FAILED ? NULL : p;
}

void tactile_unmap_device(void *p, size_t len)
{
    munmap_device_memory(p, len);
}

void *tactile_dma_alloc(size_t len, uint64_t *phys)
{
    off64_t off;
    /* MAP_PHYS | MAP_ANON: physically contiguous, and needs no special ability */
    void *p = mmap(NULL, len, PROT_READ | PROT_WRITE | PROT_NOCACHE,
                   MAP_PHYS | MAP_ANON | MAP_SHARED, NOFD, 0);

    if (p == MAP_FAILED)
        return NULL;
    if (mem_offset64(p, NOFD, len, &off, NULL) == -1) {
        munmap(p, len);
        return NULL;
    }
    memset(p, 0, len);
    *phys = (uint64_t)off;
    return p;
}

void tactile_dma_free(void *p, size_t len)
{
    munmap(p, len);
}

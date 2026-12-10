/*
 * osdep: the two things the virtio-mmio transport needs from the operating
 * system. QNX implements them in osdep_qnx.c; the end-to-end test guest has
 * Linux versions, so the transport itself is the same code in both.
 */
#ifndef TACTILE_OSDEP_H
#define TACTILE_OSDEP_H

#include <stddef.h>
#include <stdint.h>

/* Map a device's registers at a physical address, uncached. NULL on failure. */
void *tactile_map_device(uint64_t phys, size_t len);
void  tactile_unmap_device(void *p, size_t len);

/*
 * Zeroed memory the device can write to (DMA): physically contiguous, with
 * its bus address in *phys. NULL on failure.
 */
void *tactile_dma_alloc(size_t len, uint64_t *phys);
void  tactile_dma_free(void *p, size_t len);

#endif

/*
 * virtq: a split virtqueue (virtio spec 1.2, section 2.7) for a queue the
 * device only writes to, such as virtio-input's eventq. Every descriptor
 * owns one fixed-size buffer; the driver posts them all, pops the ones the
 * device filled, and posts them again.
 *
 * Portable C: the caller supplies the memory and its physical (bus)
 * address, so the same code runs against a fake device in host tests.
 * ponytail: assumes a little-endian CPU (x86_64, aarch64); add le16/le32
 * conversions before porting to a big-endian target.
 */
#ifndef TACTILE_VIRTQ_H
#define TACTILE_VIRTQ_H

#include <stddef.h>
#include <stdint.h>

#define VIRTQ_DESC_F_WRITE 2

struct virtq_desc  { uint64_t addr; uint32_t len; uint16_t flags; uint16_t next; };
struct virtq_avail { uint16_t flags; uint16_t idx; uint16_t ring[]; };
struct virtq_used_elem { uint32_t id; uint32_t len; };
struct virtq_used  { uint16_t flags; uint16_t idx; struct virtq_used_elem ring[]; };

struct virtq {
    uint16_t size;              /* number of descriptors, a power of two */
    uint32_t buflen;            /* bytes per buffer */
    struct virtq_desc  *desc;
    struct virtq_avail *avail;
    struct virtq_used  *used;
    uint8_t  *bufs;
    uint64_t desc_phys, avail_phys, used_phys;
    uint16_t last_used;         /* next used entry to read */
};

/* Bytes of memory virtq_init() needs for a queue of this size. */
size_t virtq_mem_size(uint16_t size, uint32_t buflen);

/*
 * Lay the queue out in mem (zeroed, physically contiguous, at least
 * 16-byte aligned) and post every buffer to the device.
 */
void virtq_init(struct virtq *q, void *mem, uint64_t phys, uint16_t size, uint32_t buflen);

/* Take the next filled buffer. Returns 1 and sets id/buf/len, or 0 if none. */
int virtq_pop(struct virtq *q, uint16_t *id, const void **buf, uint32_t *len);

/* Give a buffer back to the device. Call notify afterwards if needed. */
void virtq_push(struct virtq *q, uint16_t id);

#endif

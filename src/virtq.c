#include "virtq.h"

#include <string.h>

#define ALIGN(x, a) (((x) + (a) - 1) & ~((size_t)(a) - 1))

/* Offsets inside the queue memory: desc | avail | used | buffers. */
static size_t off_avail(uint16_t n) { return sizeof(struct virtq_desc) * n; }
static size_t off_used(uint16_t n)  { return ALIGN(off_avail(n) + 6 + 2u * n, 4); }
static size_t off_bufs(uint16_t n)  { return ALIGN(off_used(n) + 6 + 8u * n, 16); }

size_t virtq_mem_size(uint16_t size, uint32_t buflen)
{
    return off_bufs(size) + (size_t)size * buflen;
}

static void barrier(void)
{
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

void virtq_init(struct virtq *q, void *mem, uint64_t phys, uint16_t size, uint32_t buflen)
{
    uint8_t *m = mem;

    memset(q, 0, sizeof(*q));
    q->size = size;
    q->buflen = buflen;
    q->desc  = (struct virtq_desc *)m;
    q->avail = (struct virtq_avail *)(m + off_avail(size));
    q->used  = (struct virtq_used *)(m + off_used(size));
    q->bufs  = m + off_bufs(size);
    q->desc_phys  = phys;
    q->avail_phys = phys + off_avail(size);
    q->used_phys  = phys + off_used(size);

    for (uint16_t i = 0; i < size; i++) {
        q->desc[i].addr  = phys + off_bufs(size) + (uint64_t)i * buflen;
        q->desc[i].len   = buflen;
        q->desc[i].flags = VIRTQ_DESC_F_WRITE;
        q->desc[i].next  = 0;
        q->avail->ring[i] = i;
    }
    barrier();
    q->avail->idx = size;   /* the device may use every buffer now */
}

int virtq_pop(struct virtq *q, uint16_t *id, const void **buf, uint32_t *len)
{
    volatile uint16_t *used_idx = &q->used->idx;
    struct virtq_used_elem e;

    if (q->last_used == *used_idx)
        return 0;
    barrier();  /* read the entry only after seeing the index move */
    e = q->used->ring[q->last_used % q->size];
    q->last_used++;
    if (e.id >= q->size)
        return 0;   /* a broken device: drop the entry rather than overrun */
    *id  = (uint16_t)e.id;
    *buf = q->bufs + (size_t)e.id * q->buflen;
    *len = e.len < q->buflen ? e.len : q->buflen;
    return 1;
}

void virtq_push(struct virtq *q, uint16_t id)
{
    volatile uint16_t *avail_idx = &q->avail->idx;
    uint16_t i = *avail_idx;

    q->avail->ring[i % q->size] = id;
    barrier();  /* publish the ring entry before the index */
    *avail_idx = (uint16_t)(i + 1);
}

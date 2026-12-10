/*
 * Host test for src/virtq.c. A fake device plays QEMU's part: it takes
 * buffers from the avail ring, writes events into them and puts them on
 * the used ring. Here "physical" addresses equal host pointers.
 */
#include "../src/virtq.h"
#include "../src/vinput.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct fake_dev {
    struct virtq *q;
    uint16_t next_avail;
};

/* Device side: fill one buffer with an event. Returns 0 if the queue is empty. */
static int dev_send(struct fake_dev *d, uint32_t value)
{
    struct virtq *q = d->q;
    struct virtio_input_event ev = { EV_ABS, ABS_MT_POSITION_X, value };
    uint16_t id;

    if (d->next_avail == q->avail->idx)
        return 0;
    id = q->avail->ring[d->next_avail % q->size];
    d->next_avail++;
    assert(q->desc[id].flags == VIRTQ_DESC_F_WRITE);
    assert(q->desc[id].len == sizeof(ev));
    memcpy((void *)(uintptr_t)q->desc[id].addr, &ev, sizeof(ev));
    q->used->ring[q->used->idx % q->size].id = id;
    q->used->ring[q->used->idx % q->size].len = sizeof(ev);
    q->used->idx++;
    return 1;
}

int main(void)
{
    const uint16_t N = 64;
    size_t sz = virtq_mem_size(N, sizeof(struct virtio_input_event));
    void *mem = aligned_alloc(4096, (sz + 4095) & ~(size_t)4095);
    struct virtq q;
    struct fake_dev dev = { &q, 0 };
    uint32_t sent = 0, got = 0;

    assert(mem);
    memset(mem, 0, sz);
    virtq_init(&q, mem, (uint64_t)(uintptr_t)mem, N, sizeof(struct virtio_input_event));

    /* layout: avail after desc, used 4-aligned, buffers inside the block */
    assert((uintptr_t)q.avail == (uintptr_t)mem + 16u * N);
    assert(((uintptr_t)q.used & 3) == 0);
    assert(q.bufs + (size_t)N * q.buflen <= (uint8_t *)mem + sz);
    assert(q.avail->idx == N);

    /* nothing used yet */
    uint16_t id; const void *buf; uint32_t len;
    assert(virtq_pop(&q, &id, &buf, &len) == 0);

    /* 200 000 events in uneven bursts: crosses the 16-bit index wrap 3 times */
    while (sent < 200000) {
        int burst = 1 + (int)(sent % 61);
        for (int i = 0; i < burst && sent < 200000; i++) {
            if (!dev_send(&dev, sent))
                break;      /* queue full: the driver must drain first */
            sent++;
        }
        while (virtq_pop(&q, &id, &buf, &len)) {
            const struct virtio_input_event *ev = buf;
            assert(len == sizeof(*ev));
            assert(ev->value == got);   /* in order, nothing lost or repeated */
            got++;
            virtq_push(&q, id);
        }
    }
    assert(got == sent);

    /* a full queue: the device stops at N until the driver recycles */
    for (uint16_t i = 0; i < N; i++)
        assert(dev_send(&dev, sent + i));
    assert(dev_send(&dev, 0) == 0);

    /* a corrupt used entry (id out of range) is dropped, not followed */
    struct virtq q2;
    memset(mem, 0, sz);
    virtq_init(&q2, mem, (uint64_t)(uintptr_t)mem, N, 8);
    q2.used->ring[0].id = 9999;
    q2.used->idx = 1;
    assert(virtq_pop(&q2, &id, &buf, &len) == 0);

    printf("test_virtq: all checks passed (%u events through a %u-entry queue)\n", got, N);
    free(mem);
    return 0;
}

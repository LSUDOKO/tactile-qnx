/*
 * virtio_mmio: the virtio-mmio transport, version 2 (virtio spec 1.2,
 * section 4.2). This is how virtio devices appear where there is no PCI bus:
 * the QNX Hypervisor's vdevs ("vdev virtio-input loc 0x... intr ..."), QEMU's
 * Arm "virt" machine and QEMU's x86 "microvm".
 *
 * The device is a block of 32-bit registers at a fixed address. Everything
 * OS-specific is behind osdep.h, so this file also runs, unchanged, against
 * QEMU's real device in the end-to-end test (tests/e2e/mmio_init.c).
 */
#include "virtio_pci.h"

#include <string.h>

#include "log.h"
#include "osdep.h"

#define MMIO_MAGIC          0x000   /* "virt" */
#define MMIO_VERSION        0x004
#define MMIO_DEVICE_ID      0x008
#define MMIO_DEV_FEATURES   0x010
#define MMIO_DEV_FEAT_SEL   0x014
#define MMIO_DRV_FEATURES   0x020
#define MMIO_DRV_FEAT_SEL   0x024
#define MMIO_QUEUE_SEL      0x030
#define MMIO_QUEUE_NUM_MAX  0x034
#define MMIO_QUEUE_NUM      0x038
#define MMIO_QUEUE_READY    0x044
#define MMIO_QUEUE_NOTIFY   0x050
#define MMIO_INT_STATUS     0x060
#define MMIO_INT_ACK        0x064
#define MMIO_STATUS         0x070
#define MMIO_QUEUE_DESC     0x080   /* low word; high word at +4 */
#define MMIO_QUEUE_AVAIL    0x090
#define MMIO_QUEUE_USED     0x0a0
#define MMIO_CONFIG         0x100

#define MMIO_LEN            0x200
#define MAGIC_VALUE         0x74726976u

#define ST_ACK        1
#define ST_DRIVER     2
#define ST_DRIVER_OK  4
#define ST_FEAT_OK    8

#define R32(b, o)     (*(volatile uint32_t *)((b) + (o)))

static void w64(volatile uint8_t *b, unsigned o, uint64_t v)
{
    R32(b, o) = (uint32_t)v;
    R32(b, o + 4) = (uint32_t)(v >> 32);
}

int vmmio_open(struct vpci *d, uint64_t addr, int irq, uint32_t device_id)
{
    volatile uint8_t *m;

    memset(d, 0, sizeof(*d));
    d->irq = irq;
    m = tactile_map_device(addr, MMIO_LEN);
    if (!m) {
        tactile_log(SLOG2_ERROR, "cannot map virtio-mmio registers at 0x%llx", (unsigned long long)addr);
        return -1;
    }
    if (R32(m, MMIO_MAGIC) != MAGIC_VALUE || R32(m, MMIO_DEVICE_ID) != device_id) {
        tactile_log(SLOG2_ERROR, "no virtio device %u at 0x%llx (magic 0x%x, device id %u)",
                    device_id, (unsigned long long)addr, R32(m, MMIO_MAGIC), R32(m, MMIO_DEVICE_ID));
        tactile_unmap_device((void *)m, MMIO_LEN);
        return -1;
    }
    if (R32(m, MMIO_VERSION) != 2) {
        /* version 1 is the pre-1.0 "legacy" layout; QEMU: -global virtio-mmio.force-legacy=false */
        tactile_log(SLOG2_ERROR, "virtio-mmio version %u is not supported, need version 2",
                    R32(m, MMIO_VERSION));
        tactile_unmap_device((void *)m, MMIO_LEN);
        return -1;
    }
    d->mmio = m;
    d->device = m + MMIO_CONFIG;    /* the virtio-input config, same layout as on PCI */
    return 0;
}

int vmmio_init_device(struct vpci *d)
{
    volatile uint8_t *m = d->mmio;

    R32(m, MMIO_STATUS) = 0;                    /* reset */
    for (int i = 0; R32(m, MMIO_STATUS) != 0 && i < 1000; i++)
        ;
    R32(m, MMIO_STATUS) = ST_ACK;
    R32(m, MMIO_STATUS) = ST_ACK | ST_DRIVER;

    R32(m, MMIO_DEV_FEAT_SEL) = 1;
    if (!(R32(m, MMIO_DEV_FEATURES) & 1)) {     /* VIRTIO_F_VERSION_1 is bit 32 */
        tactile_log(SLOG2_ERROR, "device is not virtio 1.0");
        return -1;
    }
    R32(m, MMIO_DRV_FEAT_SEL) = 0;
    R32(m, MMIO_DRV_FEATURES) = 0;
    R32(m, MMIO_DRV_FEAT_SEL) = 1;
    R32(m, MMIO_DRV_FEATURES) = 1;
    R32(m, MMIO_STATUS) = ST_ACK | ST_DRIVER | ST_FEAT_OK;
    if (!(R32(m, MMIO_STATUS) & ST_FEAT_OK)) {
        tactile_log(SLOG2_ERROR, "device refused our features");
        return -1;
    }
    return 0;
}

int vmmio_setup_queue(struct vpci *d, uint16_t qidx, struct virtq *q, uint16_t max, uint32_t buflen)
{
    volatile uint8_t *m = d->mmio;
    uint32_t n;
    uint64_t phys;

    R32(m, MMIO_QUEUE_SEL) = qidx;
    n = R32(m, MMIO_QUEUE_NUM_MAX);
    if (n == 0 || R32(m, MMIO_QUEUE_READY) != 0)
        return -1;
    if (n > max)
        n = max;
    while (n & (n - 1))                         /* split queues need a power of two */
        n &= n - 1;

    d->qmem_len = (virtq_mem_size((uint16_t)n, buflen) + 4095) & ~(size_t)4095;
    d->qmem = tactile_dma_alloc(d->qmem_len, &phys);
    if (!d->qmem)
        return -1;
    virtq_init(q, d->qmem, phys, (uint16_t)n, buflen);

    R32(m, MMIO_QUEUE_NUM) = n;
    w64(m, MMIO_QUEUE_DESC, q->desc_phys);
    w64(m, MMIO_QUEUE_AVAIL, q->avail_phys);
    w64(m, MMIO_QUEUE_USED, q->used_phys);
    R32(m, MMIO_QUEUE_READY) = 1;
    return 0;
}

void vmmio_driver_ok(struct vpci *d)
{
    R32(d->mmio, MMIO_STATUS) = ST_ACK | ST_DRIVER | ST_FEAT_OK | ST_DRIVER_OK;
}

void vmmio_notify(struct vpci *d, uint16_t qidx)
{
    R32(d->mmio, MMIO_QUEUE_NOTIFY) = qidx;
}

/* Unlike PCI, reading does not acknowledge: write the bits back to drop the line. */
uint8_t vmmio_read_isr(struct vpci *d)
{
    uint32_t s = R32(d->mmio, MMIO_INT_STATUS);

    if (s)
        R32(d->mmio, MMIO_INT_ACK) = s;
    return (uint8_t)s;
}

uint8_t vmmio_status(struct vpci *d)
{
    return (uint8_t)R32(d->mmio, MMIO_STATUS);
}

void vmmio_free_queue(struct vpci *d)
{
    if (d->qmem)
        tactile_dma_free(d->qmem, d->qmem_len);
    d->qmem = NULL;
}

void vmmio_close(struct vpci *d)
{
    R32(d->mmio, MMIO_STATUS) = 0;              /* reset: the device stops DMA */
    vmmio_free_queue(d);
    tactile_unmap_device((void *)d->mmio, MMIO_LEN);
    memset(d, 0, sizeof(*d));
    d->irq = -1;
}

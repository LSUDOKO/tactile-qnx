#include "virtio_pci.h"
#include "log.h"
#include "vinput.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>

/* struct virtio_pci_common_cfg offsets (virtio spec 4.1.4.3) */
#define CC_DFSELECT   0x00
#define CC_DF         0x04
#define CC_GFSELECT   0x08
#define CC_GF         0x0c
#define CC_STATUS     0x14
#define CC_Q_SELECT   0x16
#define CC_Q_SIZE     0x18
#define CC_Q_MSIX     0x1a
#define CC_Q_ENABLE   0x1c
#define CC_Q_NOFF     0x1e
#define CC_Q_DESC     0x20
#define CC_Q_AVAIL    0x28
#define CC_Q_USED     0x30

#define ST_ACK        1
#define ST_DRIVER     2
#define ST_DRIVER_OK  4
#define ST_FEAT_OK    8

/* PCI command register bits (PCI Local Bus spec 6.2.2); <pci/pci.h> does not name them */
#define PCI_CMD_MEM       0x0002    /* memory space decode */
#define PCI_CMD_MASTER    0x0004    /* bus mastering, needed for the device's DMA */
#define PCI_CMD_INTX_OFF  0x0400    /* interrupt disable */

#define CAP_VNDR      0x09
#define CAP_COMMON    1
#define CAP_NOTIFY    2
#define CAP_ISR       3
#define CAP_DEVICE    4

#define R8(b, o)      (*(volatile uint8_t  *)((b) + (o)))
#define R16(b, o)     (*(volatile uint16_t *)((b) + (o)))
#define R32(b, o)     (*(volatile uint32_t *)((b) + (o)))

static void w64(volatile uint8_t *b, unsigned o, uint64_t v)
{
    R32(b, o) = (uint32_t)v;
    R32(b, o + 4) = (uint32_t)(v >> 32);
}

/* Map one capability's window of its BAR. */
static volatile uint8_t *map_cap(struct vpci *d, pci_ba_t *ba, int nba,
                                 uint8_t bar, uint32_t off, uint32_t len, int slot)
{
    for (int i = 0; i < nba; i++) {
        if (ba[i].bar_num != bar || ba[i].type != pci_asType_e_MEM)
            continue;
        void *p = mmap_device_memory(NULL, len, PROT_READ | PROT_WRITE | PROT_NOCACHE,
                                     0, ba[i].addr + off);
        if (p == MAP_FAILED)
            return NULL;
        d->maps[slot] = p;
        d->map_len[slot] = len;
        return p;
    }
    return NULL;
}

/* Walk the capability list and map the four virtio structures. */
static int map_caps(struct vpci *d)
{
    pci_ba_t ba[7];
    int_t nba = 7;
    uint8_t ptr = 0;

    if (pci_device_read_ba(d->hdl, &nba, ba, pci_reqType_e_UNSPECIFIED) != PCI_ERR_OK || nba <= 0)
        return -1;
    if (pci_device_cfg_rd8(d->bdf, 0x34, &ptr) != PCI_ERR_OK)
        return -1;

    for (int guard = 0; ptr >= 0x40 && guard < 48; guard++) {
        uint8_t id = 0, next = 0, type = 0, bar = 0;
        uint32_t off = 0, len = 0;

        pci_device_cfg_rd8(d->bdf, ptr, &id);
        pci_device_cfg_rd8(d->bdf, ptr + 1, &next);
        if (id == CAP_VNDR) {
            pci_device_cfg_rd8(d->bdf, ptr + 3, &type);
            pci_device_cfg_rd8(d->bdf, ptr + 4, &bar);
            pci_device_cfg_rd32(d->bdf, ptr + 8, &off);
            pci_device_cfg_rd32(d->bdf, ptr + 12, &len);
            switch (type) {
            case CAP_COMMON: d->common = map_cap(d, ba, nba, bar, off, len, 0); break;
            case CAP_NOTIFY:
                pci_device_cfg_rd32(d->bdf, ptr + 16, &d->notify_mult);
                d->notify = map_cap(d, ba, nba, bar, off, len, 1);
                break;
            case CAP_ISR:    d->isr = map_cap(d, ba, nba, bar, off, len, 2); break;
            case CAP_DEVICE: d->device = map_cap(d, ba, nba, bar, off, len, 3); break;
            }
        }
        ptr = next & 0xfc;
    }
    return (d->common && d->notify && d->isr && d->device) ? 0 : -1;
}

int vpci_open(struct vpci *d, unsigned index, uint16_t did)
{
    pci_err_t err;
    pci_cmd_t cmd = 0;
    pci_irq_t irq;
    int_t nirq = 1;

    memset(d, 0, sizeof(*d));
    d->irq = -1;
    d->bdf = pci_device_find(index, VIRTIO_PCI_VENDOR, did, PCI_CCODE_ANY);
    if (d->bdf == PCI_BDF_NONE) {
        errno = ENODEV;
        return -1;
    }
    d->hdl = pci_device_attach(d->bdf, pci_attachFlags_EXCLUSIVE_OWNER, &err);
    if (d->hdl == NULL) {
        tactile_log(SLOG2_ERROR, "pci_device_attach: %s", pci_strerror(err));
        return -1;
    }
    /* memory decode and bus mastering on; INTx left enabled */
    pci_device_read_cmd(d->bdf, &cmd);
    cmd = (pci_cmd_t)((cmd | PCI_CMD_MEM | PCI_CMD_MASTER) & ~PCI_CMD_INTX_OFF);
    pci_device_write_cmd(d->hdl, cmd, NULL);

    if (map_caps(d) != 0) {
        tactile_log(SLOG2_ERROR, "virtio capabilities not found or not mappable");
        vpci_close(d);
        errno = ENXIO;
        return -1;
    }
    if (pci_device_read_irq(d->hdl, &nirq, &irq) == PCI_ERR_OK && nirq > 0)
        d->irq = (int)irq;
    return 0;
}

int vpci_init_device(struct vpci *d)
{
    volatile uint8_t *c = d->common;
    uint32_t hi;

    if (d->mmio)
        return vmmio_init_device(d);

    R8(c, CC_STATUS) = 0;                       /* reset */
    for (int i = 0; R8(c, CC_STATUS) != 0 && i < 1000; i++)
        ;
    R8(c, CC_STATUS) = ST_ACK;
    R8(c, CC_STATUS) = ST_ACK | ST_DRIVER;

    R32(c, CC_DFSELECT) = 1;
    hi = R32(c, CC_DF);
    if (!(hi & 1)) {                            /* VIRTIO_F_VERSION_1 is bit 32 */
        tactile_log(SLOG2_ERROR, "device is not virtio 1.0");
        return -1;
    }
    R32(c, CC_GFSELECT) = 0;
    R32(c, CC_GF) = 0;
    R32(c, CC_GFSELECT) = 1;
    R32(c, CC_GF) = 1;
    R8(c, CC_STATUS) = ST_ACK | ST_DRIVER | ST_FEAT_OK;
    if (!(R8(c, CC_STATUS) & ST_FEAT_OK)) {
        tactile_log(SLOG2_ERROR, "device refused our features");
        return -1;
    }
    return 0;
}

int vpci_setup_queue(struct vpci *d, uint16_t qidx, struct virtq *q, uint16_t max, uint32_t buflen)
{
    volatile uint8_t *c = d->common;
    uint16_t n;
    off64_t phys;

    if (d->mmio)
        return vmmio_setup_queue(d, qidx, q, max, buflen);

    R16(c, CC_Q_SELECT) = qidx;
    n = R16(c, CC_Q_SIZE);
    if (n == 0)
        return -1;
    if (n > max)
        n = max;
    while (n & (n - 1))                         /* split queues need a power of two */
        n &= (uint16_t)(n - 1);

    d->qmem_len = (virtq_mem_size(n, buflen) + 4095) & ~(size_t)4095;
    d->qmem = mmap(NULL, d->qmem_len, PROT_READ | PROT_WRITE | PROT_NOCACHE,
                   MAP_PHYS | MAP_ANON | MAP_SHARED, NOFD, 0);   /* physically contiguous */
    if (d->qmem == MAP_FAILED) {
        d->qmem = NULL;
        return -1;
    }
    if (mem_offset64(d->qmem, NOFD, d->qmem_len, &phys, NULL) == -1)
        return -1;
    memset(d->qmem, 0, d->qmem_len);
    virtq_init(q, d->qmem, (uint64_t)phys, n, buflen);

    R16(c, CC_Q_SIZE) = n;
    R16(c, CC_Q_MSIX) = 0xffff;                 /* no MSI-X vector: use INTx */
    w64(c, CC_Q_DESC, q->desc_phys);
    w64(c, CC_Q_AVAIL, q->avail_phys);
    w64(c, CC_Q_USED, q->used_phys);
    if (qidx < 2)
        d->notify_off[qidx] = R16(c, CC_Q_NOFF);
    R16(c, CC_Q_ENABLE) = 1;
    return 0;
}

void vpci_driver_ok(struct vpci *d)
{
    if (d->mmio) {
        vmmio_driver_ok(d);
        return;
    }
    R8(d->common, CC_STATUS) = ST_ACK | ST_DRIVER | ST_FEAT_OK | ST_DRIVER_OK;
}

void vpci_notify(struct vpci *d, uint16_t qidx)
{
    if (d->mmio) {
        vmmio_notify(d, qidx);
        return;
    }
    R16(d->notify, (unsigned)d->notify_off[qidx < 2 ? qidx : 0] * d->notify_mult) = qidx;
}

uint8_t vpci_status(struct vpci *d)
{
    if (d->mmio)
        return vmmio_status(d);
    return R8(d->common, CC_STATUS);
}

int vpci_reinit(struct vpci *d, struct virtq *q, uint16_t max, uint32_t buflen)
{
    if (vpci_init_device(d) != 0)               /* starts with a reset: the device lets go of the ring */
        return -1;
    if (d->mmio) {
        vmmio_free_queue(d);
    } else if (d->qmem) {
        munmap(d->qmem, d->qmem_len);
        d->qmem = NULL;
    }
    if (vpci_setup_queue(d, 0, q, max, buflen) != 0)
        return -1;
    vpci_driver_ok(d);
    return 0;
}

uint8_t vpci_read_isr(struct vpci *d)
{
    if (d->mmio)
        return vmmio_read_isr(d);
    return R8(d->isr, 0);
}

uint8_t vpci_input_cfg(struct vpci *d, uint8_t select, uint8_t subsel, void *out, uint8_t outlen)
{
    return vi_cfg_read(d->device, select, subsel, out, outlen);
}

void vpci_close(struct vpci *d)
{
    if (d->mmio) {
        vmmio_close(d);
        return;
    }
    if (d->common)
        R8(d->common, CC_STATUS) = 0;           /* reset: the device stops DMA */
    for (int i = 0; i < 4; i++)
        if (d->maps[i])
            munmap_device_memory(d->maps[i], d->map_len[i]);
    if (d->qmem)
        munmap(d->qmem, d->qmem_len);
    if (d->hdl)
        pci_device_detach(d->hdl);
    memset(d, 0, sizeof(*d));
    d->irq = -1;
}

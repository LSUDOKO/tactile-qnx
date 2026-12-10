/*
 * virtio_pci: the virtio 1.0 "modern" PCI transport on QNX 8.0
 * (virtio spec 1.2, section 4.1), built on libpci from the QNX PCI server.
 *
 * A device opened with vmmio_open() instead uses the virtio-mmio transport
 * (virtio_mmio.c); the vpci_* calls below then work on it the same way.
 */
#ifndef TACTILE_VIRTIO_PCI_H
#define TACTILE_VIRTIO_PCI_H

#include <stdint.h>
#include <pci/pci.h>

#include "virtq.h"

#define VIRTIO_PCI_VENDOR       0x1af4
#define VIRTIO_PCI_DID_INPUT    0x1052      /* 0x1040 + device id 18 */

/* device status bit: the device hit an error and waits for a reset (spec 2.1) */
#define VIRTIO_STATUS_NEEDS_RESET 0x40

struct vpci {
    pci_bdf_t     bdf;
    pci_devhdl_t  hdl;
    volatile uint8_t *common;   /* struct virtio_pci_common_cfg */
    volatile uint8_t *notify;
    volatile uint8_t *isr;
    volatile uint8_t *device;   /* device-specific config */
    volatile uint8_t *mmio;     /* non-NULL: a virtio-mmio device, not PCI */
    uint32_t      notify_mult;
    uint16_t      notify_off[2];
    int           irq;          /* -1 if the PCI server gave none */
    void         *maps[4];      /* for unmapping */
    size_t        map_len[4];
    void         *qmem;         /* DMA memory for the queue */
    size_t        qmem_len;
};

/* Find the index-th virtio device with this PCI device id, attach and map it. */
int  vpci_open(struct vpci *d, unsigned index, uint16_t did);

/*
 * Open the virtio-mmio device at a physical address (the "loc" of a QNX
 * Hypervisor vdev). irq is its interrupt, or -1 to poll. Fails unless the
 * registers hold a version 2 device with this virtio device id.
 */
#define VIRTIO_ID_INPUT 18
int  vmmio_open(struct vpci *d, uint64_t addr, int irq, uint32_t device_id);

/* Reset, negotiate VIRTIO_F_VERSION_1. Returns 0 on success. */
int  vpci_init_device(struct vpci *d);

/* Allocate DMA memory and set up queue qidx as a device-writes-only queue. */
int  vpci_setup_queue(struct vpci *d, uint16_t qidx, struct virtq *q, uint16_t max, uint32_t buflen);

/* Tell the device it may start (DRIVER_OK). */
void vpci_driver_ok(struct vpci *d);

/* Device config select/subsel read (virtio-input). Returns the size field. */
uint8_t vpci_input_cfg(struct vpci *d, uint8_t select, uint8_t subsel, void *out, uint8_t outlen);

void vpci_notify(struct vpci *d, uint16_t qidx);
uint8_t vpci_status(struct vpci *d);

/*
 * Recover from VIRTIO_STATUS_NEEDS_RESET: reset the device, negotiate again
 * and bring queue 0 back with fresh ring memory. Returns 0 on success.
 */
int  vpci_reinit(struct vpci *d, struct virtq *q, uint16_t max, uint32_t buflen);
uint8_t vpci_read_isr(struct vpci *d);   /* reading acknowledges the INTx */
void vpci_close(struct vpci *d);

/* The virtio-mmio versions of the calls above; vpci_* forwards to them. */
int  vmmio_init_device(struct vpci *d);
int  vmmio_setup_queue(struct vpci *d, uint16_t qidx, struct virtq *q, uint16_t max, uint32_t buflen);
void vmmio_driver_ok(struct vpci *d);
void vmmio_notify(struct vpci *d, uint16_t qidx);
uint8_t vmmio_read_isr(struct vpci *d);
uint8_t vmmio_status(struct vpci *d);
void vmmio_free_queue(struct vpci *d);
void vmmio_close(struct vpci *d);

#endif

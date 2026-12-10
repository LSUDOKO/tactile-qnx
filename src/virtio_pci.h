/*
 * virtio_pci: the virtio 1.0 "modern" PCI transport on QNX 8.0
 * (virtio spec 1.2, section 4.1), built on libpci from the QNX PCI server.
 */
#ifndef TACTILE_VIRTIO_PCI_H
#define TACTILE_VIRTIO_PCI_H

#include <stdint.h>
#include <pci/pci.h>

#include "virtq.h"

#define VIRTIO_PCI_VENDOR       0x1af4
#define VIRTIO_PCI_DID_INPUT    0x1052      /* 0x1040 + device id 18 */

struct vpci {
    pci_bdf_t     bdf;
    pci_devhdl_t  hdl;
    volatile uint8_t *common;   /* struct virtio_pci_common_cfg */
    volatile uint8_t *notify;
    volatile uint8_t *isr;
    volatile uint8_t *device;   /* device-specific config */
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

/* Reset, negotiate VIRTIO_F_VERSION_1. Returns 0 on success. */
int  vpci_init_device(struct vpci *d);

/* Allocate DMA memory and set up queue qidx as a device-writes-only queue. */
int  vpci_setup_queue(struct vpci *d, uint16_t qidx, struct virtq *q, uint16_t max, uint32_t buflen);

/* Tell the device it may start (DRIVER_OK). */
void vpci_driver_ok(struct vpci *d);

/* Device config select/subsel read (virtio-input). Returns the size field. */
uint8_t vpci_input_cfg(struct vpci *d, uint8_t select, uint8_t subsel, void *out, uint8_t outlen);

void vpci_notify(struct vpci *d, uint16_t qidx);
uint8_t vpci_read_isr(struct vpci *d);   /* reading acknowledges the INTx */
void vpci_close(struct vpci *d);

#endif

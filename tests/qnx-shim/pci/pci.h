#ifndef QNX_SHIM_PCI_H
#define QNX_SHIM_PCI_H
#include "../qnx_common.h"

typedef unsigned pci_bdf_t;
typedef void    *pci_devhdl_t;
typedef int      pci_err_t;
typedef int      pci_irq_t;
typedef uint16_t pci_vid_t;
typedef uint16_t pci_did_t;
typedef uint32_t pci_ccode_t;
typedef uint16_t pci_cmd_t;

#define PCI_ERR_OK        0
#define PCI_BDF_NONE      ((pci_bdf_t)~0u)
#define PCI_CCODE_ANY     ((pci_ccode_t)~0u)
#define PCI_CMD_MEM       0x0002
#define PCI_CMD_MASTER    0x0004
#define PCI_CMD_INTX_OFF  0x0400

typedef enum { pci_asType_e_NONE, pci_asType_e_MEM, pci_asType_e_IO } pci_asType_e;
typedef enum { pci_reqType_e_UNSPECIFIED, pci_reqType_e_MANDATORY } pci_reqType_e;
typedef enum { pci_attachFlags_OWNER = 1, pci_attachFlags_EXCLUSIVE_OWNER = 3 } pci_attachFlags_t;

typedef struct {
    uint64_t addr;
    uint64_t size;
    int_t bar_num;
    pci_asType_e type;
} pci_ba_t;

pci_bdf_t    pci_device_find(uint_t idx, pci_vid_t vid, pci_did_t did, pci_ccode_t cc);
pci_devhdl_t pci_device_attach(pci_bdf_t bdf, pci_attachFlags_t flags, pci_err_t *err);
pci_err_t    pci_device_detach(pci_devhdl_t hdl);
pci_err_t    pci_device_read_ba(pci_devhdl_t hdl, int_t *nba, pci_ba_t *ba, pci_reqType_e req);
pci_err_t    pci_device_read_irq(pci_devhdl_t hdl, int_t *nirq, pci_irq_t *irq);
pci_err_t    pci_device_read_cmd(pci_bdf_t bdf, pci_cmd_t *cmd);
pci_err_t    pci_device_write_cmd(pci_devhdl_t hdl, pci_cmd_t cmd, pci_cmd_t *old);
pci_err_t    pci_device_cfg_rd8(pci_bdf_t bdf, uint_t off, uint8_t *val);
pci_err_t    pci_device_cfg_rd32(pci_bdf_t bdf, uint_t off, uint32_t *val);
const char  *pci_strerror(pci_err_t err);
#endif

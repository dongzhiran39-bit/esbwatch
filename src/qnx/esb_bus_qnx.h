/* esb_bus_qnx.h - QNX libpci backend for esb_bus. MIT. */
#ifndef ESB_BUS_QNX_H
#define ESB_BUS_QNX_H
#include <stddef.h>
#include <pci/pci.h>
#include "esb_hw.h"

struct esb_qnx {
    pci_bdf_t    bdf;
    pci_devhdl_t hdl;
    pci_ba_t     bar0;
    int          have_bar0;
    volatile uint8_t *regs;
    size_t       map_len;
};

extern int esb_qnx_trace;
extern int esb_qnx_cfg_direct;   /* x86: exact-width CF8/CFC config access */
int  esb_qnx_open(struct esb_qnx *q, unsigned index, struct esb_bus *bus);
void esb_qnx_close(struct esb_qnx *q);

#endif

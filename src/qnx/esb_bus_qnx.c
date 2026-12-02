/*
 * esb_bus_qnx.c - esb_bus implementation on QNX 8.0: the PCI server (libpci)
 * for discovery and configuration space, mmap_device_memory() for BAR0.
 *
 * Build with qcc and link with -l pci. Needs the PCI server (pci-server)
 * running in the target and the abilities to attach to PCI devices and
 * map physical memory (run as root in the demo image).
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <sys/neutrino.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <sys/mman.h>
#include <pci/pci.h>

#include "esb_hw.h"
#include "esb_regs.h"
#include "esb_bus_qnx.h"

int esb_qnx_trace;
#define TRACE(...) do { if (esb_qnx_trace) fprintf(stderr, "esbwatch: [pci] " __VA_ARGS__); } while (0)

static int q_rd8(void *ctx, unsigned off, uint8_t *v)
{
    struct esb_qnx *q = ctx;
    return pci_device_cfg_rd8(q->bdf, off, v) == PCI_ERR_OK ? 0 : -1;
}

static int q_rd16(void *ctx, unsigned off, uint16_t *v)
{
    struct esb_qnx *q = ctx;
    return pci_device_cfg_rd16(q->bdf, off, v) == PCI_ERR_OK ? 0 : -1;
}

static int q_wr8(void *ctx, unsigned off, uint8_t v)
{
    struct esb_qnx *q = ctx;
    return pci_device_cfg_wr8(q->hdl, off, v, NULL) == PCI_ERR_OK ? 0 : -1;
}

static int q_wr16(void *ctx, unsigned off, uint16_t v)
{
    struct esb_qnx *q = ctx;
    return pci_device_cfg_wr16(q->hdl, off, v, NULL) == PCI_ERR_OK ? 0 : -1;
}

static uint16_t q_mrd16(void *ctx, unsigned off)
{
    struct esb_qnx *q = ctx;
    return *(volatile uint16_t *)(q->regs + off);
}

static void q_mwr16(void *ctx, unsigned off, uint16_t v)
{
    struct esb_qnx *q = ctx;
    *(volatile uint16_t *)(q->regs + off) = v;
}

static void q_mwr32(void *ctx, unsigned off, uint32_t v)
{
    struct esb_qnx *q = ctx;
    *(volatile uint32_t *)(q->regs + off) = v;
}

int esb_qnx_open(struct esb_qnx *q, unsigned index, struct esb_bus *bus)
{
    pci_err_t err = PCI_ERR_OK;
    pci_ba_t ba[6];
    int_t nba = 6;

    memset(q, 0, sizeof *q);
    /* libpci's x86 hardware module touches I/O ports while translating BARs;
     * without I/O privilege that traps as SIGSEGV inside pci_device_read_ba(). */
    if (ThreadCtl(_NTO_TCTL_IO, 0) == -1) {
        fprintf(stderr, "esbwatch: ThreadCtl(_NTO_TCTL_IO): %s (run as root)\n", strerror(errno));
        return -EPERM;
    }
    TRACE("I/O privilege ok; pci_device_find\n");
    q->bdf = pci_device_find(index, ESB_PCI_VENDOR_INTEL, ESB_PCI_DEVICE_ESB_9, PCI_CCODE_ANY);
    if (q->bdf == PCI_BDF_NONE) {
        fprintf(stderr, "esbwatch: no i6300esb (8086:25ab) instance %u on the PCI bus\n", index);
        return -ENODEV;
    }
    TRACE("found bdf 0x%x, attaching\n", (unsigned)q->bdf);
    q->hdl = pci_device_attach(q->bdf, pci_attachFlags_EXCLUSIVE_OWNER, &err);
    if (q->hdl == NULL) {
        fprintf(stderr, "esbwatch: pci_device_attach: %s\n", pci_strerror(err));
        return -EBUSY;
    }
    TRACE("attached, reading BARs\n");
    err = pci_device_read_ba(q->hdl, &nba, ba, pci_reqType_e_UNSPECIFIED);
    if (err != PCI_ERR_OK || nba < 1) {
        fprintf(stderr, "esbwatch: pci_device_read_ba: %s (nba %d)\n", pci_strerror(err), (int)nba);
        pci_device_detach(q->hdl);
        return -EIO;
    }
    for (int i = 0; i < nba; i++) {
        if (ba[i].bar_num == 0 && ba[i].type == pci_asType_e_MEM) {
            q->bar0 = ba[i];
            q->have_bar0 = 1;
        }
    }
    if (!q->have_bar0) {
        fprintf(stderr, "esbwatch: BAR0 is not a memory BAR\n");
        pci_device_detach(q->hdl);
        return -EIO;
    }
    {
        /* Make sure memory decoding is on, otherwise BAR0 writes (timer preload,
         * reload/kick) go nowhere and the timer runs on its power-on preload. */
        pci_cmd_t cmd = 0, cmd_out = 0;
        err = pci_device_read_cmd(q->bdf, &cmd);
        if (err != PCI_ERR_OK) {
            fprintf(stderr, "esbwatch: pci_device_read_cmd: %s\n", pci_strerror(err));
            pci_device_detach(q->hdl);
            return -EIO;
        }
        TRACE("PCI command 0x%04x (memory decode %s)\n", (unsigned)cmd, (cmd & 0x2) ? "on" : "off");
        if (!(cmd & 0x2)) {
            err = pci_device_write_cmd(q->hdl, cmd | 0x2, &cmd_out);
            if (err != PCI_ERR_OK) {
                fprintf(stderr, "esbwatch: pci_device_write_cmd: %s\n", pci_strerror(err));
                pci_device_detach(q->hdl);
                return -EIO;
            }
            TRACE("PCI command now 0x%04x\n", (unsigned)cmd_out);
        }
    }
    TRACE("nba %d, BAR0 0x%llx size 0x%llx\n", (int)nba, (unsigned long long)q->bar0.addr, (unsigned long long)q->bar0.size);
    q->map_len = q->bar0.size < 0x1000 ? 0x1000 : (size_t)q->bar0.size;
    void *p = mmap_device_memory(NULL, q->map_len, PROT_READ | PROT_WRITE | PROT_NOCACHE, 0,
                                 (uint64_t)q->bar0.addr);
    if (p == MAP_FAILED) {
        fprintf(stderr, "esbwatch: mmap_device_memory(0x%llx): %s\n",
                (unsigned long long)q->bar0.addr, strerror(errno));
        pci_device_detach(q->hdl);
        return -EIO;
    }
    q->regs = p;
    TRACE("mapped at %p\n", p);

    bus->ctx = q;
    bus->cfg_rd8 = q_rd8;
    bus->cfg_rd16 = q_rd16;
    bus->cfg_wr8 = q_wr8;
    bus->cfg_wr16 = q_wr16;
    bus->mmio_rd16 = q_mrd16;
    bus->mmio_wr16 = q_mwr16;
    bus->mmio_wr32 = q_mwr32;
    return 0;
}

void esb_qnx_close(struct esb_qnx *q)
{
    if (q->regs) munmap_device_memory((void *)q->regs, q->map_len);
    if (q->hdl) pci_device_detach(q->hdl);
    memset(q, 0, sizeof *q);
}

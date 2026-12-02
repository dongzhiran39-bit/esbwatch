/*
 * esb_hw.h - OS-independent driver logic for the Intel 6300ESB watchdog.
 *
 * All register access goes through struct esb_bus, so the same code runs
 * against: the QNX PCI server + mmap_device_memory() (src/qnx/esb_bus_qnx.c),
 * QEMU's real i6300esb device over the qtest protocol (tools/qtest_bus.c),
 * and a software model for unit tests (sim/esb_model.c).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ESB_HW_H
#define ESB_HW_H

#include <stdint.h>

struct esb_bus {
    void *ctx;
    /* PCI configuration space, device-specific area */
    int  (*cfg_rd8)(void *ctx, unsigned off, uint8_t *val);
    int  (*cfg_rd16)(void *ctx, unsigned off, uint16_t *val);
    int  (*cfg_wr8)(void *ctx, unsigned off, uint8_t val);
    int  (*cfg_wr16)(void *ctx, unsigned off, uint16_t val);
    /* BAR0 memory-mapped registers */
    uint16_t (*mmio_rd16)(void *ctx, unsigned off);
    void (*mmio_wr16)(void *ctx, unsigned off, uint16_t val);
    void (*mmio_wr32)(void *ctx, unsigned off, uint32_t val);
};

struct esb_dev {
    const struct esb_bus *bus;
    uint32_t timeout_ms;      /* requested total timeout (stage 1 + stage 2) */
    uint32_t preload;         /* ticks programmed into each stage */
    int      nowayout;        /* set ESB_WDT_LOCK when starting */
    int      running;
    int      locked_at_probe; /* firmware/previous owner left LOCK set */
    int      boot_was_wdt;    /* ESB_WDT_TIMEOUT was set at probe */
};

/* Ticks per stage for a total timeout; the hardware runs two stages
 * back-to-back, so each gets half. Clamped to [1, ESB_PRELOAD_MAX]. */
uint32_t esb_ms_to_preload(uint32_t total_ms);
/* Effective total timeout in ns for a preload value (both stages). */
uint64_t esb_preload_to_ns(uint32_t preload);
uint32_t esb_max_timeout_ms(void);

/* Probe: program config register (reboot on, 1 kHz, no stage-1 IRQ),
 * record and clear the "previous reboot was a watchdog timeout" flag,
 * and leave the timer disabled unless it is locked. Returns 0 or -errno. */
int  esb_probe(struct esb_dev *d, const struct esb_bus *bus);
int  esb_set_timeout(struct esb_dev *d, uint32_t total_ms);
int  esb_start(struct esb_dev *d);
int  esb_stop(struct esb_dev *d);      /* -EBUSY if locked (nowayout) */
void esb_ping(struct esb_dev *d);

#endif

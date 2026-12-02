/*
 * esb_regs.h - Intel 6300ESB watchdog register map (as emulated by QEMU's
 * "i6300esb" device, hw/watchdog/wdt_i6300esb.c, and used by Linux's
 * drivers/watchdog/i6300esb.c).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ESB_REGS_H
#define ESB_REGS_H

#define ESB_PCI_VENDOR_INTEL   0x8086u
#define ESB_PCI_DEVICE_ESB_9   0x25abu  /* 6300ESB watchdog function */

/* PCI configuration space (device-specific area, 0x40..0xFF) */
#define ESB_CONFIG_REG   0x60u  /* 16-bit access */
#define ESB_LOCK_REG     0x68u  /*  8-bit access */

/* ESB_CONFIG_REG bits */
#define ESB_WDT_REBOOT   (1u << 5)  /* 1 = do NOT assert WDT_OUTPUT (no reboot) */
#define ESB_WDT_FREQ     (1u << 2)  /* 1 = 1 MHz scale, 0 = ~1 kHz scale */
#define ESB_WDT_INTTYPE  (3u << 0)  /* stage-1 action: 0 IRQ, 2 SMI, 3 disabled */

/* ESB_LOCK_REG bits */
#define ESB_WDT_FUNC     (1u << 2)  /* free-running timer mode */
#define ESB_WDT_ENABLE   (1u << 1)
#define ESB_WDT_LOCK     (1u << 0)  /* sticky until reset: "nowayout" */

/* Memory-mapped registers (BAR0, 16 bytes) */
#define ESB_TIMER1_REG   0x00u  /* 32-bit, 20 significant bits, needs unlock */
#define ESB_TIMER2_REG   0x04u  /* 32-bit, 20 significant bits, needs unlock */
#define ESB_GINTSR_REG   0x08u
#define ESB_RELOAD_REG   0x0cu  /* 16-bit */

/* ESB_RELOAD_REG bits */
#define ESB_WDT_RELOAD   (1u << 8)  /* restart stage 1 ("kick") */
#define ESB_WDT_TIMEOUT  (1u << 9)  /* previous boot ended in a WDT timeout; write 1 to clear */

/* Writing these two values to ESB_RELOAD_REG unlocks exactly one following write */
#define ESB_UNLOCK1      0x80u
#define ESB_UNLOCK2      0x86u

#define ESB_PRELOAD_MAX  0xfffffu
/* 1 kHz scale: one tick = 2^15 PCI clocks of 30 ns = 983040 ns */
#define ESB_TICK_NS_1KHZ 983040ull

#endif /* ESB_REGS_H */

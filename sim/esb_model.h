/*
 * esb_model.h - software model of QEMU's i6300esb device with a virtual
 * clock, used only by host unit tests. It follows the behaviour of
 * qemu/hw/watchdog/wdt_i6300esb.c (access widths, unlock sequence, two
 * stages, sticky lock, previous-reboot flag surviving the reset). The real
 * device is exercised separately through tools/qtest_bus.c.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ESB_MODEL_H
#define ESB_MODEL_H
#include <stdint.h>
#include "esb_hw.h"

struct esb_model {
    int reboot_enabled, clock_1mhz, int_type, free_run, locked, enabled;
    uint32_t t1, t2;
    int stage, unlock_state, previous_reboot_flag;
    uint64_t now_ns, expire_ns;   /* expire_ns == 0: timer stopped */
    int resets;                   /* number of "machine resets" performed */
    uint64_t last_reset_ns;
    int bad_width_accesses;       /* config accesses QEMU would ignore */
};

void esb_model_init(struct esb_model *m);
void esb_model_advance(struct esb_model *m, uint64_t ns);
void esb_model_bus(struct esb_model *m, struct esb_bus *bus);

#endif

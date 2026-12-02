/*
 * kicker.h - glue between the supervisor and the hardware: called on every
 * periodic tick (a QNX timer pulse on target, a virtual clock in tests).
 * SPDX-License-Identifier: MIT
 */
#ifndef KICKER_H
#define KICKER_H
#include "esb_hw.h"
#include "wdsup.h"

struct kicker {
    struct esb_dev *hw;
    struct wdsup   *sup;
    uint64_t period_ns;
    uint64_t last_kick_ns;
    uint64_t ticks, kicks, withheld;
};

void kicker_init(struct kicker *k, struct esb_dev *hw, struct wdsup *sup, uint32_t period_ms);
/* Returns 1 if the hardware was fed. */
int  kicker_tick(struct kicker *k, uint64_t now_ns);
/* Worst-case time from a critical failure to hardware reset, in ns:
 * failure is noticed at the next tick (<= period after the deadline), the
 * last kick may have happened just before, and the hardware then needs its
 * full two-stage timeout. */
uint64_t kicker_worst_reset_latency_ns(const struct kicker *k);

#endif

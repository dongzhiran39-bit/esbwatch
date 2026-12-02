/* kicker.c - see kicker.h. SPDX-License-Identifier: MIT */
#include "kicker.h"

void kicker_init(struct kicker *k, struct esb_dev *hw, struct wdsup *sup, uint32_t period_ms)
{
    k->hw = hw;
    k->sup = sup;
    k->period_ns = (uint64_t)period_ms * 1000000ull;
    k->last_kick_ns = 0;
    k->ticks = k->kicks = k->withheld = 0;
}

int kicker_tick(struct kicker *k, uint64_t now)
{
    k->ticks++;
    if (wdsup_poll(k->sup, now)) {
        esb_ping(k->hw);
        k->last_kick_ns = now;
        k->kicks++;
        return 1;
    }
    k->withheld++;
    return 0;
}

uint64_t kicker_worst_reset_latency_ns(const struct kicker *k)
{
    return k->period_ns + esb_preload_to_ns(k->hw->preload);
}

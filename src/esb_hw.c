/* esb_hw.c - see esb_hw.h. SPDX-License-Identifier: MIT */
#include "esb_hw.h"
#include "esb_regs.h"
#include <errno.h>
#include <string.h>

uint32_t esb_ms_to_preload(uint32_t total_ms)
{
    /* each stage = total/2; ticks = ceil(stage_ns / 983040) */
    uint64_t stage_ns = (uint64_t)total_ms * 1000000ull / 2u;
    uint64_t t = (stage_ns + ESB_TICK_NS_1KHZ - 1) / ESB_TICK_NS_1KHZ;
    if (t < 1) t = 1;
    if (t > ESB_PRELOAD_MAX) t = ESB_PRELOAD_MAX;
    return (uint32_t)t;
}

uint64_t esb_preload_to_ns(uint32_t preload)
{
    return 2ull * (uint64_t)preload * ESB_TICK_NS_1KHZ;
}

uint32_t esb_max_timeout_ms(void)
{
    return (uint32_t)(esb_preload_to_ns(ESB_PRELOAD_MAX) / 1000000ull);
}

static void unlock(struct esb_dev *d)
{
    d->bus->mmio_wr16(d->bus->ctx, ESB_RELOAD_REG, ESB_UNLOCK1);
    d->bus->mmio_wr16(d->bus->ctx, ESB_RELOAD_REG, ESB_UNLOCK2);
}

void esb_ping(struct esb_dev *d)
{
    unlock(d);
    d->bus->mmio_wr16(d->bus->ctx, ESB_RELOAD_REG, ESB_WDT_RELOAD);
}

int esb_set_timeout(struct esb_dev *d, uint32_t total_ms)
{
    if (total_ms == 0 || total_ms > esb_max_timeout_ms())
        return -EINVAL;
    d->preload = esb_ms_to_preload(total_ms);
    d->timeout_ms = total_ms;
    unlock(d);
    d->bus->mmio_wr32(d->bus->ctx, ESB_TIMER1_REG, d->preload);
    unlock(d);
    d->bus->mmio_wr32(d->bus->ctx, ESB_TIMER2_REG, d->preload);
    /* reload so the new preload takes effect now */
    esb_ping(d);
    return 0;
}

int esb_probe(struct esb_dev *d, const struct esb_bus *bus)
{
    uint8_t lock = 0;
    uint16_t rl;

    memset(d, 0, sizeof *d);
    d->bus = bus;

    /* WDT_OUTPUT enabled (bit5 = 0), ~1 kHz scale, stage-1 interrupt off */
    if (bus->cfg_wr16(bus->ctx, ESB_CONFIG_REG, 0x0003) != 0)
        return -EIO;
    if (bus->cfg_rd8(bus->ctx, ESB_LOCK_REG, &lock) != 0)
        return -EIO;

    rl = bus->mmio_rd16(bus->ctx, ESB_RELOAD_REG);
    if (rl & ESB_WDT_TIMEOUT) {
        d->boot_was_wdt = 1;
        unlock(d);
        bus->mmio_wr16(bus->ctx, ESB_RELOAD_REG, ESB_WDT_TIMEOUT | ESB_WDT_RELOAD);
    }

    if (lock & ESB_WDT_LOCK) {
        /* Cannot be disabled until the next reset: adopt it and keep it fed. */
        d->locked_at_probe = 1;
        d->nowayout = 1;
        d->running = (lock & ESB_WDT_ENABLE) != 0;
    } else {
        if (bus->cfg_wr8(bus->ctx, ESB_LOCK_REG, 0x00) != 0)
            return -EIO;
    }
    return 0;
}

int esb_start(struct esb_dev *d)
{
    uint8_t v = ESB_WDT_ENABLE | (d->nowayout ? ESB_WDT_LOCK : 0);
    uint8_t rb = 0;

    esb_ping(d);
    if (d->bus->cfg_wr8(d->bus->ctx, ESB_LOCK_REG, v) != 0)
        return -EIO;
    if (d->bus->cfg_rd8(d->bus->ctx, ESB_LOCK_REG, &rb) != 0)
        return -EIO;
    if (!(rb & ESB_WDT_ENABLE))
        return -EIO;
    d->running = 1;
    return 0;
}

int esb_stop(struct esb_dev *d)
{
    uint8_t rb = 0;

    esb_ping(d);
    if (d->bus->cfg_wr8(d->bus->ctx, ESB_LOCK_REG, 0x00) != 0)
        return -EIO;
    if (d->bus->cfg_rd8(d->bus->ctx, ESB_LOCK_REG, &rb) != 0)
        return -EIO;
    if (rb & ESB_WDT_ENABLE)
        return -EBUSY;      /* locked: nowayout until reset */
    d->running = 0;
    return 0;
}

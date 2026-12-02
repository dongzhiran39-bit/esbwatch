/* esb_model.c - see esb_model.h. SPDX-License-Identifier: MIT */
#include "esb_model.h"
#include "esb_regs.h"
#include <string.h>

static void dev_reset(struct esb_model *m)
{
    m->expire_ns = 0;
    m->reboot_enabled = 1;
    m->clock_1mhz = 0;
    m->int_type = 0;
    m->free_run = 0;
    m->locked = 0;
    m->enabled = 0;
    m->t1 = m->t2 = ESB_PRELOAD_MAX;
    m->stage = 1;
    m->unlock_state = 0;
    /* previous_reboot_flag deliberately survives */
}

void esb_model_init(struct esb_model *m)
{
    memset(m, 0, sizeof *m);
    dev_reset(m);
}

static void restart(struct esb_model *m, int stage)
{
    if (!m->enabled) return;
    m->stage = stage;
    uint64_t t = stage <= 1 ? m->t1 : m->t2;
    t <<= m->clock_1mhz ? 5 : 15;
    m->expire_ns = m->now_ns + t * 30u;
}

void esb_model_advance(struct esb_model *m, uint64_t ns)
{
    uint64_t end = m->now_ns + ns;
    while (m->expire_ns && m->expire_ns <= end) {
        m->now_ns = m->expire_ns;
        m->expire_ns = 0;
        if (m->stage == 1) {
            restart(m, 2);
        } else {
            if (m->reboot_enabled) {
                m->previous_reboot_flag = 1;
                m->resets++;
                m->last_reset_ns = m->now_ns;
                dev_reset(m);
            }
            if (m->free_run) restart(m, 1);
        }
    }
    m->now_ns = end;
}

static int cfg_wr16(void *ctx, unsigned off, uint16_t v)
{
    struct esb_model *m = ctx;
    if (off == ESB_CONFIG_REG) {
        m->reboot_enabled = (v & ESB_WDT_REBOOT) == 0;
        m->clock_1mhz = (v & ESB_WDT_FREQ) != 0;
        m->int_type = v & ESB_WDT_INTTYPE;
    } else if (off == ESB_LOCK_REG) {
        m->bad_width_accesses++;
    }
    return 0;
}

static int cfg_wr8(void *ctx, unsigned off, uint8_t v)
{
    struct esb_model *m = ctx;
    if (off == ESB_LOCK_REG) {
        if (!m->locked) {
            int old = m->enabled;
            m->locked = (v & ESB_WDT_LOCK) != 0;
            m->free_run = (v & ESB_WDT_FUNC) != 0;
            m->enabled = (v & ESB_WDT_ENABLE) != 0;
            if (!old && m->enabled) restart(m, 1);
            else if (!m->enabled) m->expire_ns = 0;
        }
    } else if (off == ESB_CONFIG_REG) {
        m->bad_width_accesses++;
    }
    return 0;
}

static int cfg_rd8(void *ctx, unsigned off, uint8_t *v)
{
    struct esb_model *m = ctx;
    if (off == ESB_LOCK_REG)
        *v = (m->free_run ? ESB_WDT_FUNC : 0) | (m->locked ? ESB_WDT_LOCK : 0) |
             (m->enabled ? ESB_WDT_ENABLE : 0);
    else
        *v = 0;
    return 0;
}

static int cfg_rd16(void *ctx, unsigned off, uint16_t *v)
{
    struct esb_model *m = ctx;
    if (off == ESB_CONFIG_REG)
        *v = (m->reboot_enabled ? 0 : ESB_WDT_REBOOT) | (m->clock_1mhz ? ESB_WDT_FREQ : 0) | m->int_type;
    else
        *v = 0;
    return 0;
}

static uint16_t mmio_rd16(void *ctx, unsigned off)
{
    struct esb_model *m = ctx;
    return off == ESB_RELOAD_REG && m->previous_reboot_flag ? 0x1200 : 0;
}

static void mmio_wr16(void *ctx, unsigned off, uint16_t v)
{
    struct esb_model *m = ctx;
    if (off == ESB_RELOAD_REG && v == ESB_UNLOCK1) m->unlock_state = 1;
    else if (off == ESB_RELOAD_REG && v == ESB_UNLOCK2 && m->unlock_state == 1) m->unlock_state = 2;
    else if (m->unlock_state == 2) {
        if (off == ESB_RELOAD_REG) {
            if (v & ESB_WDT_RELOAD) restart(m, 1);
            if (v & (ESB_WDT_TIMEOUT | 0x1000)) m->previous_reboot_flag = 0;
        }
        m->unlock_state = 0;
    }
}

static void mmio_wr32(void *ctx, unsigned off, uint32_t v)
{
    struct esb_model *m = ctx;
    if (off == ESB_RELOAD_REG && v == ESB_UNLOCK1) m->unlock_state = 1;
    else if (off == ESB_RELOAD_REG && v == ESB_UNLOCK2 && m->unlock_state == 1) m->unlock_state = 2;
    else if (m->unlock_state == 2) {
        if (off == ESB_TIMER1_REG) m->t1 = v & ESB_PRELOAD_MAX;
        else if (off == ESB_TIMER2_REG) m->t2 = v & ESB_PRELOAD_MAX;
        m->unlock_state = 0;
    }
}

void esb_model_bus(struct esb_model *m, struct esb_bus *b)
{
    b->ctx = m;
    b->cfg_rd8 = cfg_rd8;
    b->cfg_rd16 = cfg_rd16;
    b->cfg_wr8 = cfg_wr8;
    b->cfg_wr16 = cfg_wr16;
    b->mmio_rd16 = mmio_rd16;
    b->mmio_wr16 = mmio_wr16;
    b->mmio_wr32 = mmio_wr32;
}

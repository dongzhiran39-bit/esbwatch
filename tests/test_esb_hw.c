/* Driver logic against the software model of QEMU's i6300esb. MIT. */
#include "t.h"
#include "esb_hw.h"
#include "esb_regs.h"
#include "esb_model.h"
#include <errno.h>

static void setup(struct esb_model *m, struct esb_bus *b, struct esb_dev *d)
{
    esb_model_init(m);
    esb_model_bus(m, b);
    CHECK_EQ(esb_probe(d, b), 0);
}

int main(void)
{
    struct esb_model m; struct esb_bus b; struct esb_dev d;

    /* conversions */
    CHECK_EQ(esb_ms_to_preload(4000), 2035);
    CHECK(esb_preload_to_ns(esb_ms_to_preload(4000)) >= MS(4000));
    CHECK(esb_preload_to_ns(esb_ms_to_preload(4000)) <  MS(4002));
    CHECK_EQ(esb_ms_to_preload(1), 1);
    CHECK_EQ(esb_max_timeout_ms(), 2061582);
    CHECK_EQ(esb_ms_to_preload(0xffffffffu), ESB_PRELOAD_MAX);

    /* probe on a fresh device */
    setup(&m, &b, &d);
    CHECK_EQ(m.reboot_enabled, 1);
    CHECK_EQ(m.int_type, 3);
    CHECK_EQ(m.clock_1mhz, 0);
    CHECK_EQ(m.enabled, 0);
    CHECK_EQ(d.boot_was_wdt, 0);
    CHECK_EQ(m.bad_width_accesses, 0);
    CHECK_EQ(esb_set_timeout(&d, 0), -EINVAL);
    CHECK_EQ(esb_set_timeout(&d, esb_max_timeout_ms() + 1), -EINVAL);

    /* unfed watchdog resets after exactly both stages */
    CHECK_EQ(esb_set_timeout(&d, 4000), 0);
    CHECK_EQ(m.t1, 2035);
    CHECK_EQ(m.t2, 2035);
    CHECK_EQ(esb_start(&d), 0);
    CHECK_EQ(m.enabled, 1);
    uint64_t t0 = m.now_ns;
    esb_model_advance(&m, MS(4000));
    CHECK_EQ(m.resets, 0);
    esb_model_advance(&m, MS(2));
    CHECK_EQ(m.resets, 1);
    CHECK_EQ(m.last_reset_ns - t0, esb_preload_to_ns(2035));
    CHECK_EQ(m.previous_reboot_flag, 1);
    CHECK_EQ(m.enabled, 0);   /* device reset disables it */

    /* next boot: driver sees and clears the reboot flag */
    CHECK_EQ(esb_probe(&d, &b), 0);
    CHECK_EQ(d.boot_was_wdt, 1);
    CHECK_EQ(m.previous_reboot_flag, 0);

    /* fed watchdog never fires */
    setup(&m, &b, &d);
    esb_set_timeout(&d, 4000);
    esb_start(&d);
    for (int i = 0; i < 600; i++) { esb_model_advance(&m, MS(100)); if (i % 10 == 9) esb_ping(&d); }
    CHECK_EQ(m.resets, 0);
    /* stopping works without nowayout */
    CHECK_EQ(esb_stop(&d), 0);
    esb_model_advance(&m, MS(100000));
    CHECK_EQ(m.resets, 0);

    /* a kick only counts after the unlock sequence: a bare reload write is ignored */
    setup(&m, &b, &d);
    esb_set_timeout(&d, 1000);
    esb_start(&d);
    esb_model_advance(&m, MS(900));
    b.mmio_wr16(b.ctx, ESB_RELOAD_REG, ESB_WDT_RELOAD);   /* no unlock */
    esb_model_advance(&m, MS(200));
    CHECK_EQ(m.resets, 1);

    /* nowayout: stop must fail and the device keeps running */
    setup(&m, &b, &d);
    d.nowayout = 1;
    esb_set_timeout(&d, 2000);
    CHECK_EQ(esb_start(&d), 0);
    CHECK_EQ(m.locked, 1);
    CHECK_EQ(esb_stop(&d), -EBUSY);
    CHECK_EQ(m.enabled, 1);
    esb_model_advance(&m, MS(2100));
    CHECK_EQ(m.resets, 1);
    CHECK_EQ(m.locked, 0);   /* lock only clears on reset */

    /* adopt a watchdog that a previous owner locked and left running */
    esb_model_init(&m); esb_model_bus(&m, &b);
    b.cfg_wr8(b.ctx, ESB_LOCK_REG, ESB_WDT_ENABLE | ESB_WDT_LOCK);
    CHECK_EQ(esb_probe(&d, &b), 0);
    CHECK_EQ(d.locked_at_probe, 1);
    CHECK_EQ(d.running, 1);
    CHECK_EQ(m.enabled, 1);

    CHECK_EQ(m.bad_width_accesses, 0);
    T_DONE("test_esb_hw");
}

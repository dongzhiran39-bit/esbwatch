/*
 * qtest_check - run esb_hw.c (the same file the QNX driver links) against
 * QEMU's real i6300esb device model, using QEMU's virtual clock.
 * This validates register programming and timing; it does NOT run QNX.
 * MIT.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "qtest_bus.h"
#include "esb_regs.h"
#include "wdsup.h"
#include "kicker.h"

#define MS(x) ((uint64_t)(x) * 1000000ull)
static int fails;
#define EXPECT(c, ...) do { if (c) printf("  ok    "); else { printf("  FAIL  "); fails++; } \
    printf(__VA_ARGS__); printf("\n"); } while (0)

static const char *qemu_bin(void)
{
    const char *q = getenv("QEMU");
    return q ? q : "qemu-system-x86_64";
}

/* After a machine reset the PCI BAR and command register are cleared and
 * the device's enable bit drops; the previous-reboot flag survives. */
static int device_was_reset(struct qtest *q)
{
    return (qt_cfg_read(q, 0x04, 2) & 0x2) == 0;
}

static void boot(struct qtest *q, struct esb_bus *b, struct esb_dev *d)
{
    qtest_setup_bar(q);
    qtest_bus(q, b);
    if (esb_probe(d, b) != 0) { printf("probe failed\n"); exit(1); }
}

/* Step the virtual clock in 1 ms increments until the device resets or
 * limit_ms passes. Returns elapsed ms, or 0 on no reset. */
static uint64_t wait_reset(struct qtest *q, uint64_t limit_ms)
{
    for (uint64_t t = 1; t <= limit_ms; t++) {
        qtest_clock_step(q, MS(1));
        if (device_was_reset(q)) return t;
    }
    return 0;
}

int main(void)
{
    struct qtest q; struct esb_bus b; struct esb_dev d;

    if (qtest_start(&q, qemu_bin(), 5, NULL) != 0) { perror("qtest_start"); return 2; }
    printf("QEMU %s, -machine pc, accel=qtest, -device i6300esb at 00:05.0, -action watchdog=reset\n\n", qemu_bin());

    printf("[1] identify and probe\n");
    uint32_t id = qt_cfg_read(&q, 0x00, 4);
    EXPECT(id == ((ESB_PCI_DEVICE_ESB_9 << 16) | ESB_PCI_VENDOR_INTEL), "PCI id 0x%08x", id);
    boot(&q, &b, &d);
    uint16_t cfg = (uint16_t)qt_cfg_read(&q, ESB_CONFIG_REG, 2);
    /* Bits 5 (no-reboot) and 2 (1 MHz) must read 0. The stage-1 interrupt
     * field reads 3 on current QEMU; QEMU releases whose ESB_WDT_INTTYPE
     * mask is 0x11 (e.g. 10.0.x) read it back as 1. Both are harmless here
     * because stage 1 only restarts stage 2. */
    EXPECT((cfg & (ESB_WDT_REBOOT | ESB_WDT_FREQ)) == 0 && ((cfg & 3) == 3 || (cfg & 3) == 1),
           "config register 0x%04x: reboot on, ~1 kHz scale, stage-1 field %u", cfg, cfg & 3u);
    EXPECT(d.boot_was_wdt == 0 && d.locked_at_probe == 0, "cold boot: no previous watchdog reset, not locked");

    printf("[2] 4000 ms timeout, kicked every 1000 ms for 60 s of virtual time\n");
    EXPECT(esb_set_timeout(&d, 4000) == 0, "preload %u ticks per stage (%.3f ms total)", d.preload,
           esb_preload_to_ns(d.preload) / 1e6);
    EXPECT(esb_start(&d) == 0, "enabled");
    int reset = 0;
    for (int i = 0; i < 60 && !reset; i++) {
        qtest_clock_step(&q, MS(1000));
        reset = device_was_reset(&q);
        if (!reset) esb_ping(&d);
    }
    EXPECT(!reset, "no reset while fed (virtual clock now %.3f s)", q.now_ns / 1e9);

    printf("[3] stop kicking: device must reset after both stages\n");
    esb_ping(&d);
    uint64_t t = wait_reset(&q, 10000);
    EXPECT(t >= 4000 && t <= 4002, "machine reset %llu ms after the last kick (expected %.3f ms)",
           (unsigned long long)t, esb_preload_to_ns(d.preload) / 1e6);

    printf("[4] next boot: driver reads the previous-reboot flag\n");
    boot(&q, &b, &d);
    EXPECT(d.boot_was_wdt == 1, "boot_was_wdt = %d", d.boot_was_wdt);
    uint16_t rl = b.mmio_rd16(b.ctx, ESB_RELOAD_REG);
    EXPECT((rl & ESB_WDT_TIMEOUT) == 0, "flag cleared by driver (reload reg 0x%04x)", rl);

    printf("[5] stop() disables the timer when not locked\n");
    esb_set_timeout(&d, 2000);
    esb_start(&d);
    EXPECT(esb_stop(&d) == 0, "stop ok");
    t = wait_reset(&q, 5000);
    EXPECT(t == 0, "no reset in 5 s after stop");

    printf("[6] nowayout: lock bit holds the timer on until reset\n");
    d.nowayout = 1;
    esb_set_timeout(&d, 2000);
    esb_start(&d);
    EXPECT(esb_stop(&d) == -EBUSY, "stop refused with -EBUSY");
    t = wait_reset(&q, 5000);
    EXPECT(t >= 2000 && t <= 2002, "reset %llu ms later anyway", (unsigned long long)t);
    boot(&q, &b, &d);
    EXPECT(d.locked_at_probe == 0, "lock cleared by the reset");

    printf("[7] supervisor + kicker on QEMU's clock: control loop hangs at t=5 s\n");
    {
        struct wdsup s; struct kicker k;
        esb_set_timeout(&d, 4000);
        wdsup_init(&s);
        kicker_init(&k, &d, &s, 250);
        esb_start(&d);
        uint64_t t0 = q.now_ns;
        wdsup_arm(&s, 0);
        int ctl = wdsup_register(&s, "control-loop", 100, 0, 1, 0);
        uint64_t hang_ms = 5000, reset_ms = 0;
        for (uint64_t ms = 10; ms <= 20000; ms += 10) {
            qtest_clock_step(&q, MS(10));
            if (device_was_reset(&q)) { reset_ms = (q.now_ns - t0) / 1000000ull; break; }
            uint64_t now = q.now_ns - t0;
            if (ms < hang_ms) wdsup_beat(&s, ctl, now);
            if (ms % 250 == 0) kicker_tick(&k, now);
        }
        uint64_t bound = 100 + kicker_worst_reset_latency_ns(&k) / 1000000ull + 10;
        EXPECT(s.tripped && s.trip_reason == WDE_DEADLINE_MISS, "supervisor tripped at %.3f s (deadline miss)",
               s.trip_ns / 1e9);
        EXPECT(reset_ms > hang_ms && reset_ms - hang_ms <= bound,
               "QEMU reset the machine %llu ms after the hang (bound %llu ms)",
               (unsigned long long)(reset_ms - hang_ms), (unsigned long long)bound);
        EXPECT(k.kicks > 0 && k.withheld > 0, "%llu kicks, %llu withheld", (unsigned long long)k.kicks,
               (unsigned long long)k.withheld);
    }

    qtest_stop(&q);
    printf("\n%s (%d failed)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails ? 1 : 0;
}

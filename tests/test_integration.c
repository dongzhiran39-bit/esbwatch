/*
 * End-to-end on a virtual clock: supervisor + kicker + driver + device model.
 * Checks the reset-latency bound that the design promises. MIT.
 */
#include "t.h"
#include "esb_hw.h"
#include "esb_model.h"
#include "wdsup.h"
#include "kicker.h"
#include <string.h>

#define HW_MS     4000
#define KICK_MS   250
#define CTL_DL    100      /* control loop deadline */
#define CTL_PER   10       /* control loop period */

struct world {
    struct esb_model m; struct esb_bus b; struct esb_dev d;
    struct wdsup s; struct kicker k;
    int ctl, tel;
};

static void boot(struct world *w)
{
    esb_model_init(&w->m);
    esb_model_bus(&w->m, &w->b);
    CHECK_EQ(esb_probe(&w->d, &w->b), 0);
    CHECK_EQ(esb_set_timeout(&w->d, HW_MS), 0);
    wdsup_init(&w->s);
    kicker_init(&w->k, &w->d, &w->s, KICK_MS);
    CHECK_EQ(esb_start(&w->d), 0);
    wdsup_arm(&w->s, 0);
    w->ctl = wdsup_register(&w->s, "control-loop", CTL_DL, 0, 100, 0);
    w->tel = wdsup_register(&w->s, "telemetry", 2000, WDSUP_F_NONCRITICAL, 101, 0);
}

/* Run until end_ms. ctl stops beating at ctl_stop_ms (hang) or closes
 * abnormally at ctl_crash_ms; telemetry stops at tel_stop_ms. Returns the
 * virtual time of the first reset in ms, or 0. */
static uint64_t run(struct world *w, uint64_t end_ms, uint64_t ctl_stop_ms,
                    uint64_t ctl_crash_ms, uint64_t tel_stop_ms)
{
    uint32_t lcg = 12345;
    uint64_t next_ctl = CTL_PER;
    for (uint64_t t = 1; t <= end_ms; t++) {
        esb_model_advance(&w->m, MS(1));
        if (w->m.resets) return w->m.last_reset_ns / 1000000ull;
        uint64_t now = MS(t);
        if (t == next_ctl && t < ctl_stop_ms && t < ctl_crash_ms) {
            wdsup_beat(&w->s, w->ctl, now);
            lcg = lcg * 1103515245u + 12345u;
            next_ctl = t + CTL_PER - 3 + (lcg >> 16) % 7;   /* 7..13 ms jitter */
        }
        if (t == ctl_crash_ms) wdsup_close(&w->s, w->ctl, 0, now);
        if (t % 500 == 0 && t < tel_stop_ms) wdsup_beat(&w->s, w->tel, now);
        if (t % KICK_MS == 0) kicker_tick(&w->k, now);
    }
    return 0;
}

int main(void)
{
    static struct world w;
    uint64_t r, bound_ms;

    /* 1. healthy for 10 virtual minutes: no reset, every tick feeds */
    boot(&w);
    r = run(&w, 600000, UINT64_MAX, UINT64_MAX, UINT64_MAX);
    CHECK_EQ(r, 0);
    CHECK_EQ(w.k.kicks, 600000 / KICK_MS);
    CHECK_EQ(w.k.withheld, 0);
    CHECK(w.s.c[w.ctl].worst_gap_ns <= MS(13));
    printf("healthy: 600 s, %llu kicks, ctl worst gap %.1f ms, 0 resets\n",
           (unsigned long long)w.k.kicks, w.s.c[w.ctl].worst_gap_ns / 1e6);

    bound_ms = CTL_DL + kicker_worst_reset_latency_ns(&w.k) / 1000000ull + 1;

    /* 2. control loop hangs at t=10 s: reset within the bound */
    boot(&w);
    r = run(&w, 60000, 10000, UINT64_MAX, UINT64_MAX);
    CHECK(r > 0);
    CHECK_EQ(w.s.tripped, 1);
    CHECK_EQ(w.s.trip_reason, WDE_DEADLINE_MISS);
    CHECK(r - 10000 <= bound_ms);
    CHECK(r - 10000 >= HW_MS - KICK_MS);
    printf("hang at 10000 ms: trip at %llu ms, reset at %llu ms (bound %llu ms after hang)\n",
           (unsigned long long)(w.s.trip_ns / 1000000ull), (unsigned long long)r,
           (unsigned long long)bound_ms);

    /* 3. control loop crashes (connection closed without magic) at t=20 s */
    boot(&w);
    r = run(&w, 60000, UINT64_MAX, 20000, UINT64_MAX);
    CHECK(r > 0);
    CHECK_EQ(w.s.trip_reason, WDE_ABNORMAL_CLOSE);
    CHECK_EQ(w.s.trip_ns, MS(20000));
    CHECK(r - 20000 <= KICK_MS + HW_MS + 2);
    printf("crash at 20000 ms: trip at %llu ms, reset at %llu ms\n",
           (unsigned long long)(w.s.trip_ns / 1000000ull), (unsigned long long)r);

    /* 4. non-critical telemetry dies: logged, no reset */
    boot(&w);
    r = run(&w, 60000, UINT64_MAX, UINT64_MAX, 5000);
    CHECK_EQ(r, 0);
    CHECK_EQ(w.s.c[w.tel].state, WDC_FAILED);
    CHECK_EQ(w.s.tripped, 0);
    printf("telemetry (non-critical) stops at 5000 ms: failure logged, 0 resets\n");

    /* 5. after the reset the next boot knows why */
    boot(&w);
    run(&w, 60000, 1000, UINT64_MAX, UINT64_MAX);
    CHECK_EQ(w.m.resets, 1);
    CHECK_EQ(esb_probe(&w.d, &w.b), 0);
    CHECK_EQ(w.d.boot_was_wdt, 1);

    T_DONE("test_integration");
}

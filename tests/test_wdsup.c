/* Supervisor policy. MIT. */
#include "t.h"
#include "wdsup.h"
#include <string.h>

static int count_ev(const struct wdsup *s, enum wdsup_event e)
{
    int n = 0; const struct wdsup_log *l;
    for (unsigned i = 0; (l = wdsup_log_at(s, i)); i++) if (l->ev == e) n++;
    return n;
}

int main(void)
{
    struct wdsup s;

    /* arming and registration basics */
    wdsup_init(&s);
    CHECK_EQ(wdsup_poll(&s, 0), 0);          /* not armed: never feed */
    wdsup_arm(&s, 0);
    CHECK_EQ(wdsup_poll(&s, 0), 1);          /* armed, no clients: feed */
    CHECK_EQ(wdsup_register(&s, "x", 0, 0, 1, 0), -1);

    int a = wdsup_register(&s, "ctl", 100, 0, 10, MS(0));
    int b = wdsup_register(&s, "telemetry", 1000, WDSUP_F_NONCRITICAL, 11, MS(0));
    CHECK(a >= 0 && b >= 0 && a != b);
    CHECK_EQ(wdsup_active_count(&s), 2);
    CHECK_EQ(wdsup_next_deadline(&s), MS(100));   /* non-critical ignored */
    CHECK_EQ(wdsup_beat(&s, a, MS(90)), 0);
    CHECK_EQ(wdsup_poll(&s, MS(150)), 1);
    CHECK_EQ(wdsup_next_deadline(&s), MS(190));
    CHECK_EQ(wdsup_poll(&s, MS(190)), 1);         /* exactly at deadline: on time */

    /* non-critical miss: logged, keeps feeding */
    for (uint64_t t = 150; t <= 1500; t += 50) CHECK_EQ(wdsup_beat(&s, a, MS(t)), 0);
    CHECK_EQ(wdsup_poll(&s, MS(1500)), 1);
    CHECK_EQ(s.c[b].state, WDC_FAILED);
    CHECK_EQ(s.tripped, 0);
    CHECK_EQ(count_ev(&s, WDE_DEADLINE_MISS), 1);
    wdsup_close(&s, b, 0, MS(1500));              /* frees non-critical slot */
    CHECK_EQ(s.c[b].state, WDC_FREE);
    CHECK_EQ(s.tripped, 0);

    /* critical miss: latched trip; later beats do not rescue */
    CHECK_EQ(wdsup_poll(&s, MS(1601)), 0);
    CHECK_EQ(s.tripped, 1);
    CHECK_EQ(s.trip_client, a);
    CHECK_EQ(s.trip_reason, WDE_DEADLINE_MISS);
    CHECK_EQ(s.trip_ns, MS(1601));
    CHECK_EQ(wdsup_beat(&s, a, MS(1602)), -1);
    CHECK_EQ(wdsup_poll(&s, MS(1700)), 0);
    CHECK_EQ(count_ev(&s, WDE_TRIP), 1);

    /* a late beat is a miss, even if no poll ran in between */
    wdsup_init(&s); wdsup_arm(&s, 0);
    a = wdsup_register(&s, "ctl", 100, 0, 10, 0);
    CHECK_EQ(wdsup_beat(&s, a, MS(101)), -1);
    CHECK_EQ(s.tripped, 1);

    /* clean close does not trip, abnormal close does */
    wdsup_init(&s); wdsup_arm(&s, 0);
    a = wdsup_register(&s, "a", 100, 0, 10, 0);
    b = wdsup_register(&s, "b", 100, 0, 11, 0);
    wdsup_close(&s, a, 1, MS(50));
    CHECK_EQ(s.tripped, 0);
    CHECK_EQ(s.c[a].state, WDC_FREE);
    CHECK_EQ(wdsup_poll(&s, MS(60)), 1);
    wdsup_close(&s, b, 0, MS(70));
    CHECK_EQ(s.tripped, 1);
    CHECK_EQ(s.trip_reason, WDE_ABNORMAL_CLOSE);
    CHECK_EQ(s.c[b].state, WDC_FAILED);           /* kept for status */
    CHECK_EQ(wdsup_poll(&s, MS(80)), 0);

    /* table capacity */
    wdsup_init(&s);
    for (int i = 0; i < WDSUP_MAX_CLIENTS; i++) CHECK(wdsup_register(&s, "c", 10, 0, i, 0) >= 0);
    CHECK_EQ(wdsup_register(&s, "c", 10, 0, 99, 0), -1);

    /* worst gap statistics */
    wdsup_init(&s); wdsup_arm(&s, 0);
    a = wdsup_register(&s, "j", 100, 0, 1, 0);
    wdsup_beat(&s, a, MS(10)); wdsup_beat(&s, a, MS(20)); wdsup_beat(&s, a, MS(95)); wdsup_beat(&s, a, MS(100));
    CHECK_EQ(s.c[a].worst_gap_ns, MS(75));
    CHECK_EQ(s.c[a].beats, 4);

    /* log ring keeps the newest entries */
    wdsup_init(&s);
    for (int i = 0; i < WDSUP_LOG_LEN + 10; i++) { int id = wdsup_register(&s, "r", 10, 0, i, MS(i)); wdsup_close(&s, id, 1, MS(i)); }
    CHECK_EQ(s.log_count, WDSUP_LOG_LEN);
    CHECK_EQ(wdsup_log_at(&s, WDSUP_LOG_LEN - 1)->ev, WDE_CLEAN_CLOSE);
    CHECK(wdsup_log_at(&s, WDSUP_LOG_LEN) == NULL);
    CHECK_EQ(s.log_total, 2 * (WDSUP_LOG_LEN + 10));
    CHECK(wdsup_log_seq(&s, 0) == NULL);                       /* overwritten */
    CHECK(wdsup_log_seq(&s, s.log_total) == NULL);             /* not yet */
    CHECK(wdsup_log_seq(&s, s.log_total - 1) == wdsup_log_at(&s, WDSUP_LOG_LEN - 1));

    T_DONE("test_wdsup");
}

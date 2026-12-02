/* wdsup.c - see wdsup.h. SPDX-License-Identifier: MIT */
#include "wdsup.h"
#include <string.h>

#define MS(x) ((uint64_t)(x) * 1000000ull)

static void logev(struct wdsup *s, uint64_t t, enum wdsup_event ev, int id, uint64_t detail)
{
    struct wdsup_log *l = &s->log[(s->log_head + s->log_count) % WDSUP_LOG_LEN];
    if (s->log_count == WDSUP_LOG_LEN)
        s->log_head = (s->log_head + 1) % WDSUP_LOG_LEN;
    else
        s->log_count++;
    s->log_total++;
    l->t_ns = t;
    l->ev = ev;
    l->client = id;
    l->detail = detail;
    l->name[0] = 0;
    if (id >= 0 && id < WDSUP_MAX_CLIENTS) {
        strncpy(l->name, s->c[id].name, WDSUP_NAME_LEN - 1);
        l->name[WDSUP_NAME_LEN - 1] = 0;
    }
}

const struct wdsup_log *wdsup_log_at(const struct wdsup *s, unsigned i)
{
    if (i >= s->log_count) return NULL;
    return &s->log[(s->log_head + i) % WDSUP_LOG_LEN];
}

const struct wdsup_log *wdsup_log_seq(const struct wdsup *s, uint64_t seq)
{
    uint64_t first = s->log_total - s->log_count;
    if (seq < first || seq >= s->log_total) return NULL;
    return wdsup_log_at(s, (unsigned)(seq - first));
}

const char *wdsup_event_name(enum wdsup_event e)
{
    switch (e) {
    case WDE_REGISTER:       return "register";
    case WDE_CLEAN_CLOSE:    return "clean-close";
    case WDE_DEADLINE_MISS:  return "deadline-miss";
    case WDE_ABNORMAL_CLOSE: return "abnormal-close";
    case WDE_TRIP:           return "TRIP";
    case WDE_ARM:            return "arm";
    case WDE_DISARM:         return "disarm";
    }
    return "?";
}

void wdsup_init(struct wdsup *s)
{
    memset(s, 0, sizeof *s);
    s->trip_client = -1;
}

void wdsup_arm(struct wdsup *s, uint64_t now)
{
    s->armed = 1;
    logev(s, now, WDE_ARM, -1, 0);
}

static void trip(struct wdsup *s, int id, enum wdsup_event why, uint64_t now)
{
    if (s->tripped) return;
    s->tripped = 1;
    s->trip_client = id;
    s->trip_reason = why;
    s->trip_ns = now;
    logev(s, now, WDE_TRIP, id, 0);
}

static void fail(struct wdsup *s, int id, enum wdsup_event why, uint64_t now, uint64_t detail)
{
    struct wdsup_client *c = &s->c[id];
    c->state = WDC_FAILED;
    logev(s, now, why, id, detail);
    if (!(c->flags & WDSUP_F_NONCRITICAL))
        trip(s, id, why, now);
}

int wdsup_register(struct wdsup *s, const char *name, uint32_t deadline_ms,
                   uint32_t flags, int32_t pid, uint64_t now)
{
    if (!name || deadline_ms == 0) return -1;
    for (int i = 0; i < WDSUP_MAX_CLIENTS; i++) {
        struct wdsup_client *c = &s->c[i];
        if (c->state != WDC_FREE) continue;
        memset(c, 0, sizeof *c);
        c->state = WDC_ACTIVE;
        strncpy(c->name, name, WDSUP_NAME_LEN - 1);
        c->deadline_ms = deadline_ms;
        c->flags = flags;
        c->pid = pid;
        c->registered_ns = now;
        c->last_beat_ns = now;    /* first deadline counts from registration */
        logev(s, now, WDE_REGISTER, i, deadline_ms);
        return i;
    }
    return -1;
}

int wdsup_beat(struct wdsup *s, int id, uint64_t now)
{
    if (id < 0 || id >= WDSUP_MAX_CLIENTS) return -1;
    struct wdsup_client *c = &s->c[id];
    if (c->state != WDC_ACTIVE) return -1;
    /* A beat that arrives after the deadline does not rescue the client:
     * evaluate first, exactly as a poll at this instant would. */
    if (now - c->last_beat_ns > MS(c->deadline_ms)) {
        fail(s, id, WDE_DEADLINE_MISS, now, now - c->last_beat_ns - MS(c->deadline_ms));
        return -1;
    }
    uint64_t gap = now - c->last_beat_ns;
    if (c->beats && gap > c->worst_gap_ns) c->worst_gap_ns = gap;
    c->last_beat_ns = now;
    c->beats++;
    return 0;
}

void wdsup_close(struct wdsup *s, int id, int clean, uint64_t now)
{
    if (id < 0 || id >= WDSUP_MAX_CLIENTS) return;
    struct wdsup_client *c = &s->c[id];
    if (c->state == WDC_ACTIVE) {
        if (clean) {
            logev(s, now, WDE_CLEAN_CLOSE, id, 0);
        } else {
            fail(s, id, WDE_ABNORMAL_CLOSE, now, 0);
        }
    }
    /* Keep failed critical slots visible for status; free the rest. */
    if (c->state != WDC_FAILED || (c->flags & WDSUP_F_NONCRITICAL))
        c->state = WDC_FREE;
}

int wdsup_poll(struct wdsup *s, uint64_t now)
{
    for (int i = 0; i < WDSUP_MAX_CLIENTS; i++) {
        struct wdsup_client *c = &s->c[i];
        if (c->state != WDC_ACTIVE) continue;
        if (now - c->last_beat_ns > MS(c->deadline_ms))
            fail(s, i, WDE_DEADLINE_MISS, now, now - c->last_beat_ns - MS(c->deadline_ms));
    }
    if (!s->armed || s->tripped) return 0;
    s->kicks++;
    return 1;
}

uint64_t wdsup_next_deadline(const struct wdsup *s)
{
    uint64_t best = UINT64_MAX;
    for (int i = 0; i < WDSUP_MAX_CLIENTS; i++) {
        const struct wdsup_client *c = &s->c[i];
        if (c->state != WDC_ACTIVE || (c->flags & WDSUP_F_NONCRITICAL)) continue;
        uint64_t d = c->last_beat_ns + MS(c->deadline_ms);
        if (d < best) best = d;
    }
    return best;
}

int wdsup_active_count(const struct wdsup *s)
{
    int n = 0;
    for (int i = 0; i < WDSUP_MAX_CLIENTS; i++)
        if (s->c[i].state == WDC_ACTIVE) n++;
    return n;
}

/*
 * wdsup.h - deadline supervisor that decides whether the hardware watchdog
 * may be fed. OS-independent: time is passed in, nothing blocks.
 *
 * Model: critical clients register with a heartbeat deadline. The kicker
 * feeds the hardware only while every critical client is healthy. Once a
 * critical client misses its deadline, or its connection closes without the
 * "magic close" (process crashed, was killed, or exited without saying
 * goodbye), the supervisor latches TRIPPED and stops feeding. The hardware
 * then resets the machine after its own timeout, so a hung supervisor or a
 * hung kernel ends the same way.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef WDSUP_H
#define WDSUP_H

#include <stdint.h>
#include <stddef.h>

#define WDSUP_MAX_CLIENTS  32
#define WDSUP_NAME_LEN     32
#define WDSUP_LOG_LEN      64

#define WDSUP_F_NONCRITICAL  0x1u   /* failures are logged, never trip */

enum wdsup_cstate { WDC_FREE = 0, WDC_ACTIVE, WDC_FAILED };

enum wdsup_event {
    WDE_REGISTER = 1, WDE_CLEAN_CLOSE, WDE_DEADLINE_MISS,
    WDE_ABNORMAL_CLOSE, WDE_TRIP, WDE_ARM, WDE_DISARM
};

struct wdsup_client {
    enum wdsup_cstate state;
    char     name[WDSUP_NAME_LEN];
    uint32_t deadline_ms;
    uint32_t flags;
    int32_t  pid;
    uint64_t registered_ns;
    uint64_t last_beat_ns;
    uint64_t beats;
    uint64_t worst_gap_ns;     /* longest observed interval between beats */
};

struct wdsup_log {
    uint64_t t_ns;
    enum wdsup_event ev;
    int      client;           /* -1 if not client-specific */
    char     name[WDSUP_NAME_LEN];
    uint64_t detail;           /* e.g. late-by ns */
};

struct wdsup {
    struct wdsup_client c[WDSUP_MAX_CLIENTS];
    int      armed;            /* hardware feeding enabled at all */
    int      tripped;
    int      trip_client;
    enum wdsup_event trip_reason;
    uint64_t trip_ns;
    uint64_t kicks;
    struct wdsup_log log[WDSUP_LOG_LEN];
    unsigned log_head, log_count;
    uint64_t log_total;        /* events ever logged */
};

void wdsup_init(struct wdsup *s);
void wdsup_arm(struct wdsup *s, uint64_t now_ns);
/* Returns client id >= 0, or -1 if full / bad args. */
int  wdsup_register(struct wdsup *s, const char *name, uint32_t deadline_ms,
                    uint32_t flags, int32_t pid, uint64_t now_ns);
int  wdsup_beat(struct wdsup *s, int id, uint64_t now_ns);
/* clean != 0: client said goodbye (magic close). */
void wdsup_close(struct wdsup *s, int id, int clean, uint64_t now_ns);
/* Evaluate deadlines; returns 1 if the hardware may be fed now. */
int  wdsup_poll(struct wdsup *s, uint64_t now_ns);
/* Earliest time at which some ACTIVE critical client would miss. */
uint64_t wdsup_next_deadline(const struct wdsup *s);
int  wdsup_active_count(const struct wdsup *s);
const char *wdsup_event_name(enum wdsup_event e);
/* Iterate log oldest-first; returns NULL when done. */
const struct wdsup_log *wdsup_log_at(const struct wdsup *s, unsigned i);
/* Entry with absolute sequence number seq (0 = first event ever), or NULL
 * if it was overwritten or does not exist yet. */
const struct wdsup_log *wdsup_log_seq(const struct wdsup *s, uint64_t seq);

#endif

/*
 * esbwatch.h - client interface of the esbwatch resource manager (QNX 8.0).
 *
 *   fd = open("/dev/esbwatch", O_RDWR);
 *   struct esbw_register r = { "control-loop", 100, 0 };
 *   devctl(fd, DCMD_ESBW_REGISTER, &r, sizeof r, NULL);
 *   for (;;) { do_work(); devctl(fd, DCMD_ESBW_BEAT, NULL, 0, NULL); }
 *   ...
 *   write(fd, "V", 1); close(fd);          // clean goodbye
 *
 * Any write() is also a heartbeat. If the process dies, the kernel closes
 * its connections and esbwatch sees a close without the 'V': that is a
 * crash, and a critical client's crash stops the hardware watchdog feed.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ESBWATCH_H
#define ESBWATCH_H

#include <stdint.h>

#define ESBW_PATH      "/dev/esbwatch"
#define ESBW_NAME_LEN  32
#define ESBW_F_NONCRITICAL 0x1u

struct esbw_register {
    char     name[ESBW_NAME_LEN];
    uint32_t deadline_ms;
    uint32_t flags;
};

struct esbw_client_status {
    char     name[ESBW_NAME_LEN];
    int32_t  pid;
    uint32_t state;          /* 1 active, 2 failed */
    uint32_t deadline_ms;
    uint32_t flags;
    uint64_t beats;
    uint64_t age_ns;         /* time since last beat */
    uint64_t worst_gap_ns;
};

#define ESBW_MAX_STATUS 32
struct esbw_status {
    uint32_t hw_timeout_ms;
    uint32_t kick_period_ms;
    uint32_t armed, tripped, nowayout, boot_was_wdt;
    int32_t  trip_client;
    uint32_t trip_reason;
    uint64_t uptime_ns;
    uint64_t trip_ns;
    uint64_t kicks, withheld;
    uint64_t worst_tick_lateness_ns;   /* kicker timer jitter observed */
    uint32_t nclients;
    struct esbw_client_status c[ESBW_MAX_STATUS];
};

#ifdef __QNXNTO__
#include <devctl.h>
#define DCMD_ESBW_REGISTER  __DIOT(_DCMD_MISC, 0xB0, struct esbw_register)
#define DCMD_ESBW_BEAT      __DION(_DCMD_MISC, 0xB1)
#define DCMD_ESBW_STATUS    __DIOF(_DCMD_MISC, 0xB2, struct esbw_status)
#define DCMD_ESBW_GOODBYE   __DION(_DCMD_MISC, 0xB3)
#endif

#endif

/*
 * esbctl - client for esbwatch (QNX 8.0).
 *
 *   esbctl status
 *   esbctl run NAME DEADLINE_MS PERIOD_MS [-p prio] [-N] [-s seconds]
 *              [--hang-after S] [--crash-after S] [--spin-after S]
 *   esbctl hog [-p prio] [-s seconds]
 *
 * "run" plays a critical periodic task: it registers, then beats every
 * PERIOD_MS on an absolute-time schedule (clock_nanosleep TIMER_ABSTIME)
 * and reports its own wake-up jitter. The fault options make the demo:
 *   --hang-after S   stop beating but stay alive (blocked forever)
 *   --crash-after S  abort(); the kernel closes the connection for us
 *   --spin-after S   runaway busy loop at the task's own priority
 * "hog" burns CPU at a chosen priority to show it cannot delay the kicker.
 *
 * SPDX-License-Identifier: MIT
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <sched.h>
#include <devctl.h>
#include "esbwatch.h"

static uint64_t mono_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void set_prio(int prio)
{
    if (prio <= 0) return;
    struct sched_param sp = { .sched_priority = prio };
    int r = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
    if (r != EOK) fprintf(stderr, "esbctl: SCHED_FIFO %d: %s\n", prio, strerror(r));
}

static int cmd_status(void)
{
    int fd = open(ESBW_PATH, O_RDONLY);
    if (fd < 0) { perror(ESBW_PATH); return 1; }
    static struct esbw_status st;
    int r = devctl(fd, DCMD_ESBW_STATUS, &st, sizeof st, NULL);
    close(fd);
    if (r != EOK) { fprintf(stderr, "esbctl: status: %s\n", strerror(r)); return 1; }
    printf("hardware   i6300esb, timeout %u ms, kick every %u ms%s\n", st.hw_timeout_ms,
           st.kick_period_ms, st.nowayout ? ", nowayout" : "");
    printf("state      %s, uptime %.3f s, %llu kicks, %llu withheld\n",
           st.tripped ? "TRIPPED (not feeding)" : (st.armed ? "feeding" : "idle"),
           st.uptime_ns / 1e9, (unsigned long long)st.kicks, (unsigned long long)st.withheld);
    printf("kicker     worst timer lateness %.3f ms\n", st.worst_tick_lateness_ns / 1e6);
    if (st.boot_was_wdt) printf("last boot  ended in a WATCHDOG RESET\n");
    if (st.tripped) printf("tripped    at %.3f s\n", st.trip_ns / 1e9);
    for (uint32_t i = 0; i < st.nclients; i++) {
        struct esbw_client_status *c = &st.c[i];
        printf("  %-20s pid %-8d %-7s deadline %5u ms  age %8.3f ms  worst gap %8.3f ms  %llu beats%s\n",
               c->name, (int)c->pid, c->state == 1 ? "ok" : "FAILED", c->deadline_ms, c->age_ns / 1e6,
               c->worst_gap_ns / 1e6, (unsigned long long)c->beats,
               (c->flags & ESBW_F_NONCRITICAL) ? " (non-critical)" : "");
    }
    return 0;
}

static int cmd_hog(int prio, double secs)
{
    set_prio(prio);
    printf("esbctl hog: spinning at priority %d for %.0f s\n", prio, secs);
    uint64_t end = mono_ns() + (uint64_t)(secs * 1e9);
    volatile uint64_t x = 0;
    while (mono_ns() < end) x++;
    return 0;
}

static int cmd_run(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "esbctl run NAME DEADLINE_MS PERIOD_MS [options]\n"); return 2; }
    struct esbw_register r;
    memset(&r, 0, sizeof r);
    strncpy(r.name, argv[0], sizeof r.name - 1);
    r.deadline_ms = (uint32_t)strtoul(argv[1], NULL, 0);
    uint32_t period_ms = (uint32_t)strtoul(argv[2], NULL, 0);
    double hang = -1, crash = -1, spin = -1, secs = -1;
    int prio = 0;
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "--hang-after") && i + 1 < argc) hang = atof(argv[++i]);
        else if (!strcmp(argv[i], "--crash-after") && i + 1 < argc) crash = atof(argv[++i]);
        else if (!strcmp(argv[i], "--spin-after") && i + 1 < argc) spin = atof(argv[++i]);
        else if (!strcmp(argv[i], "-s") && i + 1 < argc) secs = atof(argv[++i]);
        else if (!strcmp(argv[i], "-p") && i + 1 < argc) prio = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-N")) r.flags |= ESBW_F_NONCRITICAL;
        else { fprintf(stderr, "esbctl: unknown option %s\n", argv[i]); return 2; }
    }
    if (period_ms == 0 || period_ms >= r.deadline_ms) {
        fprintf(stderr, "esbctl: period must be > 0 and shorter than the deadline\n");
        return 2;
    }
    set_prio(prio);

    int fd = open(ESBW_PATH, O_RDWR);
    if (fd < 0) { perror(ESBW_PATH); return 1; }
    int e = devctl(fd, DCMD_ESBW_REGISTER, &r, sizeof r, NULL);
    if (e != EOK) { fprintf(stderr, "esbctl: register: %s\n", strerror(e)); return 1; }
    printf("%s: registered, deadline %u ms, beating every %u ms%s\n", r.name, r.deadline_ms, period_ms,
           (r.flags & ESBW_F_NONCRITICAL) ? " (non-critical)" : "");

    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    uint64_t start = mono_ns(), worst = 0, beats = 0, last_report = start;
    for (;;) {
        next.tv_nsec += (long)period_ms * 1000000L;
        while (next.tv_nsec >= 1000000000L) { next.tv_nsec -= 1000000000L; next.tv_sec++; }
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
        uint64_t now = mono_ns();
        uint64_t due = (uint64_t)next.tv_sec * 1000000000ull + (uint64_t)next.tv_nsec;
        if (now > due && now - due > worst) worst = now - due;
        double t = (now - start) / 1e9;

        if (hang >= 0 && t >= hang) {
            printf("%s: HANG injected at %.3f s (alive, no more heartbeats)\n", r.name, t);
            fflush(stdout);
            for (;;) pause();
        }
        if (crash >= 0 && t >= crash) {
            printf("%s: CRASH injected at %.3f s (abort)\n", r.name, t);
            fflush(stdout);
            abort();
        }
        if (spin >= 0 && t >= spin) {
            printf("%s: RUNAWAY injected at %.3f s (busy loop)\n", r.name, t);
            fflush(stdout);
            for (volatile uint64_t x = 0;; x++) ;
        }
        e = devctl(fd, DCMD_ESBW_BEAT, NULL, 0, NULL);
        if (e != EOK) {
            fprintf(stderr, "%s: beat rejected: %s\n", r.name, strerror(e));
            return 1;
        }
        beats++;
        if (now - last_report >= 5000000000ull) {
            printf("%s: %.0f s, %llu beats, worst wake-up lateness %.3f ms\n", r.name, t,
                   (unsigned long long)beats, worst / 1e6);
            fflush(stdout);
            last_report = now;
        }
        if (secs >= 0 && t >= secs) break;
    }
    devctl(fd, DCMD_ESBW_GOODBYE, NULL, 0, NULL);
    close(fd);
    printf("%s: done, clean goodbye after %llu beats\n", r.name, (unsigned long long)beats);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && !strcmp(argv[1], "status")) return cmd_status();
    if (argc >= 2 && !strcmp(argv[1], "run")) return cmd_run(argc - 2, argv + 2);
    if (argc >= 2 && !strcmp(argv[1], "hog")) {
        int prio = 10; double secs = 30;
        for (int i = 2; i < argc; i++) {
            if (!strcmp(argv[i], "-p") && i + 1 < argc) prio = atoi(argv[++i]);
            else if (!strcmp(argv[i], "-s") && i + 1 < argc) secs = atof(argv[++i]);
        }
        return cmd_hog(prio, secs);
    }
    fprintf(stderr, "usage: esbctl status | run NAME DEADLINE_MS PERIOD_MS [opts] | hog [-p prio] [-s secs]\n");
    return 2;
}

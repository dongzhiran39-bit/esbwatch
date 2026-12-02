/*
 * esbwatch - QNX 8.0 resource manager that drives the Intel 6300ESB
 * hardware watchdog (QEMU "-device i6300esb") and feeds it only while every
 * registered critical process is meeting its heartbeat deadline.
 *
 *   esbwatch [-t hw_timeout_ms] [-k kick_period_ms] [-p priority]
 *            [-d default_deadline_ms] [-i pci_index] [-n] [-v] [-L]
 *
 * One thread, one dispatch loop. A periodic timer delivers a pulse at the
 * configured priority; client messages are served at the client's priority
 * (QNX priority inheritance), so a low-priority client cannot delay a kick.
 *
 * SPDX-License-Identifier: MIT
 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <sched.h>
#include <sys/neutrino.h>

struct esbw_ocb;
#define IOFUNC_OCB_T struct esbw_ocb
#include <sys/iofunc.h>
#include <sys/dispatch.h>

#include "esb_hw.h"
#include "wdsup.h"
#include "kicker.h"
#include "esbwatch.h"
#include "esb_bus_qnx.h"

struct esbw_ocb {
    iofunc_ocb_t hdr;     /* must be first */
    int client;           /* wdsup client id, -1 if not registered */
    int magic;            /* 'V' written or GOODBYE: close is clean */
};

static struct {
    struct esb_qnx  pci;
    struct esb_bus  bus;
    struct esb_dev  hw;
    struct wdsup    sup;
    struct kicker   k;
    uint32_t hw_timeout_ms, kick_ms, default_deadline_ms;
    int      prio, verbose;
    uint64_t t0_ns, next_tick_ns, worst_late_ns;
    volatile sig_atomic_t quit;
} g = { .hw_timeout_ms = 4000, .kick_ms = 250, .default_deadline_ms = 1000, .prio = 40 };

static iofunc_attr_t      attr;
static iofunc_mount_t     mountpoint;
static resmgr_connect_funcs_t connect_funcs;
static resmgr_io_funcs_t  io_funcs;

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec - g.t0_ns;
}

static struct esbw_ocb *ocb_calloc(resmgr_context_t *ctp, iofunc_attr_t *a)
{
    (void)ctp; (void)a;
    struct esbw_ocb *o = calloc(1, sizeof *o);
    if (o) o->client = -1;
    return o;
}

static void ocb_free(struct esbw_ocb *o)
{
    free(o);
}

static iofunc_funcs_t ocb_funcs = { .nfuncs = _IOFUNC_NFUNCS, .ocb_calloc = ocb_calloc, .ocb_free = ocb_free };

static void report_new_events(void)
{
    static uint64_t next_seq;
    const struct wdsup_log *l;
    if (next_seq + WDSUP_LOG_LEN < g.sup.log_total) next_seq = g.sup.log_total - WDSUP_LOG_LEN;
    for (; (l = wdsup_log_seq(&g.sup, next_seq)); next_seq++)
        fprintf(stderr, "esbwatch: %10.3f s  %-14s %s\n", l->t_ns / 1e9,
                wdsup_event_name(l->ev), l->name[0] ? l->name : "");
}

static int on_tick(message_context_t *ctp, int code, unsigned flags, void *handle)
{
    (void)ctp; (void)code; (void)flags; (void)handle;
    uint64_t now = now_ns();
    if (g.next_tick_ns && now > g.next_tick_ns) {
        uint64_t late = now - g.next_tick_ns;
        if (late > g.worst_late_ns) g.worst_late_ns = late;
    }
    g.next_tick_ns = now + (uint64_t)g.kick_ms * 1000000ull;
    int was_tripped = g.sup.tripped;
    kicker_tick(&g.k, now);
    if (g.sup.tripped && !was_tripped)
        fprintf(stderr, "esbwatch: feeding stopped; hardware reset expected within %u ms\n",
                g.hw_timeout_ms + g.kick_ms);
    report_new_events();
    return 0;
}

static int io_write(resmgr_context_t *ctp, io_write_t *msg, struct esbw_ocb *ocb)
{
    int status = iofunc_write_verify(ctp, msg, (void *)ocb, NULL);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;

    size_t n = _IO_WRITE_GET_NBYTES(msg);
    char buf[64];
    size_t take = n < sizeof buf ? n : sizeof buf;
    if (take && resmgr_msgread(ctp, buf, take, sizeof(msg->i)) < 0) return errno;
    if (take && memchr(buf, 'V', take)) ocb->magic = 1;

    uint64_t now = now_ns();
    if (ocb->client < 0) {
        char name[WDSUP_NAME_LEN];
        snprintf(name, sizeof name, "pid%d", (int)ctp->info.pid);
        ocb->client = wdsup_register(&g.sup, name, g.default_deadline_ms, 0, ctp->info.pid, now);
        if (ocb->client < 0) return ENOSPC;
    } else if (wdsup_beat(&g.sup, ocb->client, now) < 0) {
        return ETIMEDOUT;
    }
    _IO_SET_WRITE_NBYTES(ctp, n);
    return _RESMGR_NPARTS(0);
}

static struct esbw_status st;

static void fill_status(void)
{
    uint64_t now = now_ns();
    memset(&st, 0, sizeof st);
    st.hw_timeout_ms = g.hw_timeout_ms;
    st.kick_period_ms = g.kick_ms;
    st.armed = g.sup.armed;
    st.tripped = g.sup.tripped;
    st.nowayout = g.hw.nowayout;
    st.boot_was_wdt = g.hw.boot_was_wdt;
    st.trip_client = g.sup.trip_client;
    st.trip_reason = g.sup.trip_reason;
    st.uptime_ns = now;
    st.trip_ns = g.sup.trip_ns;
    st.kicks = g.k.kicks;
    st.withheld = g.k.withheld;
    st.worst_tick_lateness_ns = g.worst_late_ns;
    for (int i = 0; i < WDSUP_MAX_CLIENTS && st.nclients < ESBW_MAX_STATUS; i++) {
        const struct wdsup_client *c = &g.sup.c[i];
        if (c->state == WDC_FREE) continue;
        struct esbw_client_status *o = &st.c[st.nclients++];
        memcpy(o->name, c->name, sizeof o->name);
        o->pid = c->pid;
        o->state = c->state;
        o->deadline_ms = c->deadline_ms;
        o->flags = c->flags;
        o->beats = c->beats;
        o->age_ns = now - c->last_beat_ns;
        o->worst_gap_ns = c->worst_gap_ns;
    }
}

static int io_devctl(resmgr_context_t *ctp, io_devctl_t *msg, struct esbw_ocb *ocb)
{
    int status = iofunc_devctl_default(ctp, msg, (void *)ocb);
    if (status != _RESMGR_DEFAULT) return status;

    void *data = _DEVCTL_DATA(msg->i);
    uint64_t now = now_ns();

    switch (msg->i.dcmd) {
    case DCMD_ESBW_REGISTER: {
        struct esbw_register r;
        if (msg->i.nbytes < sizeof r) return EINVAL;
        memcpy(&r, data, sizeof r);
        r.name[ESBW_NAME_LEN - 1] = 0;
        if (ocb->client >= 0) return EBUSY;
        if (r.deadline_ms == 0) return EINVAL;
        ocb->client = wdsup_register(&g.sup, r.name, r.deadline_ms,
                                     (r.flags & ESBW_F_NONCRITICAL) ? WDSUP_F_NONCRITICAL : 0,
                                     ctp->info.pid, now);
        if (ocb->client < 0) return ENOSPC;
        report_new_events();
        break;
    }
    case DCMD_ESBW_BEAT:
        if (ocb->client < 0) return ENOENT;
        if (wdsup_beat(&g.sup, ocb->client, now) < 0) return ETIMEDOUT;
        break;
    case DCMD_ESBW_GOODBYE:
        ocb->magic = 1;
        break;
    case DCMD_ESBW_STATUS:
        fill_status();
        memset(&msg->o, 0, sizeof msg->o);
        msg->o.nbytes = sizeof st;
        SETIOV(&ctp->iov[0], &msg->o, sizeof msg->o);
        SETIOV(&ctp->iov[1], &st, sizeof st);
        return _RESMGR_NPARTS(2);
    default:
        return ENOSYS;
    }
    memset(&msg->o, 0, sizeof msg->o);
    return _RESMGR_PTR(ctp, &msg->o, sizeof msg->o);
}

/* `cat /dev/esbwatch` prints a status page. */
static char text[4096];
static int text_len;

static int io_read(resmgr_context_t *ctp, io_read_t *msg, struct esbw_ocb *ocb)
{
    int status = iofunc_read_verify(ctp, msg, (void *)ocb, NULL);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;

    if (ocb->hdr.offset == 0) {
        fill_status();
        int n = snprintf(text, sizeof text,
            "esbwatch: i6300esb %s, timeout %u ms, kick %u ms, %s%s\n"
            "uptime %.3f s, kicks %llu, withheld %llu, worst kick lateness %.3f ms\n",
            st.armed ? "armed" : "idle", st.hw_timeout_ms, st.kick_period_ms,
            st.tripped ? "TRIPPED" : "feeding", st.nowayout ? ", nowayout" : "",
            st.uptime_ns / 1e9, (unsigned long long)st.kicks, (unsigned long long)st.withheld,
            st.worst_tick_lateness_ns / 1e6);
        if (st.boot_was_wdt && n < (int)sizeof text)
            n += snprintf(text + n, sizeof text - n, "previous boot ended in a watchdog reset\n");
        for (uint32_t i = 0; i < st.nclients && n < (int)sizeof text; i++) {
            struct esbw_client_status *c = &st.c[i];
            n += snprintf(text + n, sizeof text - n,
                "  %-20s pid %-8d %-7s deadline %5u ms  last beat %8.3f ms ago  worst gap %8.3f ms  beats %llu%s\n",
                c->name, (int)c->pid, c->state == WDC_ACTIVE ? "ok" : "FAILED", c->deadline_ms,
                c->age_ns / 1e6, c->worst_gap_ns / 1e6, (unsigned long long)c->beats,
                (c->flags & ESBW_F_NONCRITICAL) ? "  (non-critical)" : "");
        }
        text_len = n < (int)sizeof text ? n : (int)sizeof text - 1;
    }
    off_t off = ocb->hdr.offset;
    size_t want = _IO_READ_GET_NBYTES(msg);
    size_t avail = off < text_len ? (size_t)(text_len - off) : 0;
    size_t n = want < avail ? want : avail;
    ocb->hdr.offset += n;
    _IO_SET_READ_NBYTES(ctp, n);
    if (n == 0) return _RESMGR_NPARTS(0);
    SETIOV(ctp->iov, text + off, n);
    return _RESMGR_NPARTS(1);
}

static int io_close_ocb(resmgr_context_t *ctp, void *reserved, struct esbw_ocb *ocb)
{
    if (ocb->client >= 0) {
        wdsup_close(&g.sup, ocb->client, ocb->magic, now_ns());
        report_new_events();
    }
    return iofunc_close_ocb_default(ctp, reserved, (void *)ocb);
}

static void on_signal(int sig)
{
    (void)sig;
    g.quit = 1;
}

static void usage(void)
{
    fprintf(stderr, "usage: esbwatch [-t hw_timeout_ms] [-k kick_ms] [-p prio] "
                    "[-d default_deadline_ms] [-i pci_index] [-n] [-v] [-L]\n");
    exit(2);
}

int main(int argc, char **argv)
{
    unsigned pci_index = 0;
    int nowayout = 0, opt;

    while ((opt = getopt(argc, argv, "t:k:p:d:i:nvL")) != -1) {
        switch (opt) {
        case 't': g.hw_timeout_ms = (uint32_t)strtoul(optarg, NULL, 0); break;
        case 'k': g.kick_ms = (uint32_t)strtoul(optarg, NULL, 0); break;
        case 'p': g.prio = atoi(optarg); break;
        case 'd': g.default_deadline_ms = (uint32_t)strtoul(optarg, NULL, 0); break;
        case 'i': pci_index = (unsigned)strtoul(optarg, NULL, 0); break;
        case 'n': nowayout = 1; break;
        case 'v': g.verbose++; esb_qnx_trace = 1; break;
        case 'L': esb_qnx_cfg_direct = 0; break;
        default: usage();
        }
    }
    if (g.kick_ms == 0 || g.kick_ms * 2 > g.hw_timeout_ms) {
        fprintf(stderr, "esbwatch: kick period must be > 0 and at most half the hardware timeout\n");
        return 2;
    }

    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    g.t0_ns = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;

    struct sched_param sp = { .sched_priority = g.prio };
    if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) != EOK)
        fprintf(stderr, "esbwatch: warning: could not set SCHED_FIFO priority %d\n", g.prio);

    if (esb_qnx_open(&g.pci, pci_index, &g.bus) != 0) return 1;
    if (g.verbose) fprintf(stderr, "esbwatch: probing\n");
    if (esb_probe(&g.hw, &g.bus) != 0) { fprintf(stderr, "esbwatch: probe failed\n"); return 1; }
    fprintf(stderr, "esbwatch: i6300esb at BAR0 0x%llx%s%s\n", (unsigned long long)g.pci.bar0.addr,
            g.hw.boot_was_wdt ? "; PREVIOUS BOOT ENDED IN A WATCHDOG RESET" : "",
            g.hw.locked_at_probe ? "; found locked and running, adopting it" : "");
    if (nowayout) g.hw.nowayout = 1;
    if (esb_set_timeout(&g.hw, g.hw_timeout_ms) != 0) {
        fprintf(stderr, "esbwatch: timeout %u ms out of range (max %u)\n", g.hw_timeout_ms, esb_max_timeout_ms());
        return 1;
    }

    wdsup_init(&g.sup);
    kicker_init(&g.k, &g.hw, &g.sup, g.kick_ms);

    dispatch_t *dpp = dispatch_create();
    if (!dpp) { perror("dispatch_create"); return 1; }

    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &io_funcs);
    io_funcs.read = io_read;
    io_funcs.write = io_write;
    io_funcs.devctl = io_devctl;
    io_funcs.close_ocb = io_close_ocb;

    iofunc_attr_init(&attr, S_IFCHR | 0666, NULL, NULL);
    mountpoint.funcs = &ocb_funcs;
    attr.mount = &mountpoint;

    resmgr_attr_t rattr;
    memset(&rattr, 0, sizeof rattr);
    rattr.nparts_max = 2;
    rattr.msg_max_size = 2048;
    if (resmgr_attach(dpp, &rattr, ESBW_PATH, _FTYPE_ANY, 0, &connect_funcs, &io_funcs, &attr) == -1) {
        perror("resmgr_attach");
        return 1;
    }

    int code = pulse_attach(dpp, MSG_FLAG_ALLOC_PULSE, 0, on_tick, NULL);
    int coid = message_connect(dpp, MSG_FLAG_SIDE_CHANNEL);
    if (code < 0 || coid < 0) { perror("pulse_attach/message_connect"); return 1; }

    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, g.prio, code, 0);
    timer_t tid;
    if (timer_create(CLOCK_MONOTONIC, &ev, &tid) == -1) { perror("timer_create"); return 1; }
    struct itimerspec its;
    its.it_value.tv_sec = g.kick_ms / 1000;
    its.it_value.tv_nsec = (long)(g.kick_ms % 1000) * 1000000L;
    its.it_interval = its.it_value;

    if (esb_start(&g.hw) != 0) { fprintf(stderr, "esbwatch: could not enable the watchdog\n"); return 1; }
    wdsup_arm(&g.sup, now_ns());
    g.next_tick_ns = now_ns() + (uint64_t)g.kick_ms * 1000000ull;
    timer_settime(tid, 0, &its, NULL);
    fprintf(stderr, "esbwatch: %s ready: hw timeout %u ms (%u ticks/stage), kick every %u ms at priority %d%s\n",
            ESBW_PATH, g.hw_timeout_ms, g.hw.preload, g.kick_ms, g.prio, g.hw.nowayout ? ", nowayout" : "");

    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);

    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    while (!g.quit) {
        dispatch_context_t *c = dispatch_block(ctp);
        if (c == NULL) {
            if (errno == EINTR) continue;
            perror("dispatch_block");
            break;
        }
        ctp = c;
        dispatch_handler(ctp);
    }

    timer_delete(tid);
    if (!g.sup.tripped && esb_stop(&g.hw) == 0)
        fprintf(stderr, "esbwatch: exiting, watchdog disabled\n");
    else
        fprintf(stderr, "esbwatch: exiting, watchdog left running (nowayout or tripped)\n");
    return 0;
}

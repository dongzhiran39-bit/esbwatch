/* qtest_bus.c - see qtest_bus.h. MIT. */
#define _GNU_SOURCE
#include "qtest_bus.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>

static char *cmd(struct qtest *q, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static char line[256];

static char *cmd(struct qtest *q, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(q->to, fmt, ap);
    va_end(ap);
    fputc('\n', q->to);
    fflush(q->to);
    for (;;) {
        if (!fgets(line, sizeof line, q->from)) {
            fprintf(stderr, "qtest: QEMU closed the connection\n");
            exit(2);
        }
        if (strncmp(line, "IRQ", 3) == 0) continue;   /* async notifications */
        break;
    }
    if (q->verbose) fprintf(stderr, "qtest> %s", line);
    if (strncmp(line, "OK", 2) != 0) {
        fprintf(stderr, "qtest: unexpected reply: %s", line);
        exit(2);
    }
    return line;
}

static uint64_t val_of(const char *reply)
{
    const char *p = strchr(reply, ' ');
    return p ? strtoull(p + 1, NULL, 0) : 0;
}

int qtest_start(struct qtest *q, const char *qemu, unsigned dev, const char *extra)
{
    int in[2], out[2];
    memset(q, 0, sizeof *q);
    q->devfn = dev;
    q->bar0 = 0xfebf0000ull;
    q->verbose = getenv("QTEST_VERBOSE") != NULL;
    if (pipe(in) || pipe(out)) return -1;
    q->pid = fork();
    if (q->pid < 0) return -1;
    if (q->pid == 0) {
        char devarg[64];
        snprintf(devarg, sizeof devarg, "i6300esb,addr=0x%x", dev);
        dup2(in[0], 0); dup2(out[1], 1);
        close(in[1]); close(out[0]);
        const char *argv[24]; int n = 0;
        argv[n++] = qemu;
        argv[n++] = "-machine"; argv[n++] = "pc,accel=qtest";
        argv[n++] = "-nodefaults"; argv[n++] = "-display"; argv[n++] = "none";
        argv[n++] = "-qtest"; argv[n++] = "stdio";
        argv[n++] = "-qtest-log"; argv[n++] = "/dev/null";
        argv[n++] = "-device"; argv[n++] = devarg;
        argv[n++] = "-action"; argv[n++] = extra ? extra : "watchdog=reset";
        if (getenv("QEMU_DATADIR")) { argv[n++] = "-L"; argv[n++] = getenv("QEMU_DATADIR"); }
        argv[n] = NULL;
        execvp(qemu, (char *const *)argv);
        perror("exec qemu");
        _exit(127);
    }
    close(in[0]); close(out[1]);
    q->to = fdopen(in[1], "w");
    q->from = fdopen(out[0], "r");
    return 0;
}

void qtest_stop(struct qtest *q)
{
    if (q->to) fclose(q->to);
    if (q->from) fclose(q->from);
    if (q->pid > 0) { kill(q->pid, SIGTERM); waitpid(q->pid, NULL, 0); }
}

static uint32_t cf8(struct qtest *q, unsigned off)
{
    return 0x80000000u | (q->devfn << 11) | (off & 0xfcu);
}

uint32_t qt_cfg_read(struct qtest *q, unsigned off, int width)
{
    cmd(q, "outl 0xcf8 0x%x", cf8(q, off));
    switch (width) {
    case 1: return (uint32_t)val_of(cmd(q, "inb 0x%x", 0xcfc + (off & 3)));
    case 2: return (uint32_t)val_of(cmd(q, "inw 0x%x", 0xcfc + (off & 2)));
    default: return (uint32_t)val_of(cmd(q, "inl 0xcfc"));
    }
}

void qt_cfg_write(struct qtest *q, unsigned off, uint32_t val, int width)
{
    cmd(q, "outl 0xcf8 0x%x", cf8(q, off));
    switch (width) {
    case 1: cmd(q, "outb 0x%x 0x%x", 0xcfc + (off & 3), val & 0xff); break;
    case 2: cmd(q, "outw 0x%x 0x%x", 0xcfc + (off & 2), val & 0xffff); break;
    default: cmd(q, "outl 0xcfc 0x%x", val); break;
    }
}

void qtest_setup_bar(struct qtest *q)
{
    qt_cfg_write(q, 0x10, (uint32_t)q->bar0, 4);
    uint16_t c = (uint16_t)qt_cfg_read(q, 0x04, 2);
    qt_cfg_write(q, 0x04, c | 0x2, 2);     /* memory space enable */
}

uint64_t qtest_clock_step(struct qtest *q, uint64_t ns)
{
    q->now_ns = val_of(cmd(q, "clock_step %llu", (unsigned long long)ns));
    return q->now_ns;
}

static int b_rd8(void *c, unsigned off, uint8_t *v)   { *v = (uint8_t)qt_cfg_read(c, off, 1); return 0; }
static int b_rd16(void *c, unsigned off, uint16_t *v) { *v = (uint16_t)qt_cfg_read(c, off, 2); return 0; }
static int b_wr8(void *c, unsigned off, uint8_t v)    { qt_cfg_write(c, off, v, 1); return 0; }
static int b_wr16(void *c, unsigned off, uint16_t v)  { qt_cfg_write(c, off, v, 2); return 0; }
static uint16_t m_rd16(void *c, unsigned off)
{
    struct qtest *q = c;
    return (uint16_t)val_of(cmd(q, "readw 0x%llx", (unsigned long long)(q->bar0 + off)));
}
static void m_wr16(void *c, unsigned off, uint16_t v)
{
    struct qtest *q = c;
    cmd(q, "writew 0x%llx 0x%x", (unsigned long long)(q->bar0 + off), v);
}
static void m_wr32(void *c, unsigned off, uint32_t v)
{
    struct qtest *q = c;
    cmd(q, "writel 0x%llx 0x%x", (unsigned long long)(q->bar0 + off), v);
}

void qtest_bus(struct qtest *q, struct esb_bus *b)
{
    b->ctx = q;
    b->cfg_rd8 = b_rd8; b->cfg_rd16 = b_rd16;
    b->cfg_wr8 = b_wr8; b->cfg_wr16 = b_wr16;
    b->mmio_rd16 = m_rd16; b->mmio_wr16 = m_wr16; b->mmio_wr32 = m_wr32;
}

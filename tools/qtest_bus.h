/*
 * qtest_bus.h - an esb_bus backed by a real QEMU process running the
 * i6300esb device under the qtest accelerator. Config space goes through
 * the PC's 0xCF8/0xCFC ports, BAR0 through qtest memory reads/writes, and
 * time is QEMU's virtual clock advanced with "clock_step".
 * Host-only test tooling; not part of the QNX driver. MIT.
 */
#ifndef QTEST_BUS_H
#define QTEST_BUS_H
#include <stdint.h>
#include <stdio.h>
#include "esb_hw.h"

struct qtest {
    FILE *to, *from;
    int pid;
    unsigned devfn;      /* PCI device number on bus 0 */
    uint64_t bar0;       /* where we place BAR0 */
    uint64_t now_ns;     /* virtual clock as reported by QEMU */
    int verbose;
};

int  qtest_start(struct qtest *q, const char *qemu, unsigned dev, const char *extra);
void qtest_stop(struct qtest *q);
uint32_t qt_cfg_read(struct qtest *q, unsigned off, int width);
void qt_cfg_write(struct qtest *q, unsigned off, uint32_t val, int width);
/* Assign BAR0 and enable memory decoding (what firmware/PCI server does). */
void qtest_setup_bar(struct qtest *q);
uint64_t qtest_clock_step(struct qtest *q, uint64_t ns);
void qtest_bus(struct qtest *q, struct esb_bus *b);

#endif

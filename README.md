# esbwatch — a deadline-aware hardware watchdog for QNX 8.0

`esbwatch` is a QNX 8.0 driver and resource manager for the **Intel 6300ESB
watchdog**, the watchdog that QEMU emulates (`-device i6300esb`). It feeds the
hardware **only while every registered critical process meets its heartbeat
deadline**. If a control loop hangs, spins, or crashes, the feeding stops and
the hardware resets the machine within a bound you can compute ahead of time.

> **Status (honest):** runs on **QNX 8.0 in QEMU** (x86_64, TCG). The full
> demo has been observed: a fed watchdog, then an injected hang, `TRIP`, a
> hardware reset by QEMU's i6300esb, and on reboot "previous boot ended in a
> watchdog reset" (`docs/evidence/demo-console.log`). The aarch64le build
> compiles but has not been run. On x86 the 0x60/0x68 config registers are
> written at exact width through 0xCF8/0xCFC, because libpci issued 32-bit
> accesses that QEMU's model ignores. Details in
> [docs/STATUS.md](docs/STATUS.md).

Category: **Low-level Software** (board support component / device driver).

## Why

A watchdog kicker that kicks on a timer, like a generic `wdtkick`, only proves that
the scheduler still runs. It does not show that the 1 kHz motor-control
loop, the infusion-rate controller, or the brake-by-wire task is alive.
On a robot or a medical device the dangerous failure is often the opposite.
The OS is fine, but one task hangs on a lock or loops forever while the
watchdog stays fed.

`esbwatch` ties the hardware watchdog to the tasks that matter:

* Critical tasks open `/dev/esbwatch`, register a deadline (say 100 ms), and
  send a heartbeat each cycle.
* A timer pulse at high priority (default 40, `SCHED_FIFO`) checks the
  deadlines every kick period. It feeds the 6300ESB only if all critical
  clients are on time.
* When a critical task misses its deadline, the supervisor **trips**. A task
  can also trip it by closing `/dev/esbwatch` without the magic `'V'`: QNX
  closes a dead process's connections, so a crash shows up as a close.
  A trip latches and feeding stops for good. The hardware then resets the
  machine after its two-stage timeout. If the supervisor or the kernel hangs
  instead, the machine still resets, because nothing feeds the watchdog.
* On the next boot the driver reads the 6300ESB "previous reboot was a
  watchdog timeout" flag and reports it. The same flag is in
  `cat /dev/esbwatch` and `esbctl status`.

The worst-case time from a hang to a reset is
`deadline + kick_period + hw_timeout`. With 100 ms, 250 ms and 4000 ms that is
4351 ms. The host tests check this bound, and so does the run on QEMU's own
device model.

## What is QNX-specific

| Where | QNX feature |
|---|---|
| `src/qnx/esb_bus_qnx.c` | PCI server API: `pci_device_find`, `pci_device_attach(EXCLUSIVE_OWNER)`, `pci_device_read_ba`, `pci_device_cfg_rd8/16`, `pci_device_cfg_wr8/16`; `mmap_device_memory(PROT_NOCACHE)` for BAR0 |
| `src/qnx/esbwatch.c` | Resource manager at `/dev/esbwatch` (`resmgr_attach`, `iofunc_*`, custom OCB via `iofunc_funcs_t`); `devctl()` commands; `io_close_ocb` for crash detection; `timer_create` + `SIGEV_PULSE` into the dispatch loop (`pulse_attach`, `message_connect`); `SCHED_FIFO` priority; QNX priority inheritance on messages |
| `src/qnx/esbctl.c` | Client: `devctl(DCMD_ESBW_*)`, `clock_nanosleep(TIMER_ABSTIME)` periodic task, fault injection (hang, crash, runaway), CPU hog at chosen priority |
| `include/esbwatch.h` | `__DIOT/__DIOF/__DION` devctl encodings |
| `qnx/Makefile` | `qcc -Vgcc_ntox86_64` / `-Vgcc_ntoaarch64le`, `-l pci` |

The hardware logic (`src/esb_hw.c`) and the policy (`src/wdsup.c`,
`src/kicker.c`) are portable C11. That is how they are tested on Linux.

## Build and run

### Host tests (no QNX needed)

```sh
make test                  # unit + virtual-clock integration tests
make qtest QEMU=/path/to/qemu-system-x86_64   # needs a QEMU built with qtest
```

Debian/Ubuntu QEMU packages ship without the qtest accelerator. Build one with
`./configure --target-list=x86_64-softmmu && ninja qemu-system-x86_64`, and set
`QEMU_DATADIR=<qemu-src>/pc-bios`. A recorded run is in
[docs/qtest-run.txt](docs/qtest-run.txt).

### QNX 8.0 (target: QEMU x86_64; toolchain: QNX SDP 8.0 `qcc`)

```sh
source ~/qnx800/qnxsdp-env.sh
make -C qnx ARCHES=x86_64          # -> qnx/out-qnx/x86_64/{esbwatch,esbctl}
# build a QEMU image with mkqnximage, copy the two binaries in, then boot it
# with the watchdog attached:
tools/run-qemu.sh <image-dir> reset   # adds: -device i6300esb -action watchdog=reset
```

In the QNX guest:

```sh
esbwatch -t 4000 -k 250 -p 40 &
esbctl run control-loop 100 10 -p 30 --hang-after 20 &
esbctl run telemetry 2000 500 -N &      # non-critical: failures are logged only
cat /dev/esbwatch
```

The demo can be replayed headless with
`python3 tools/qnx_console.py qemu-image docs/evidence/demo-console.log tools/demo-scenario.txt`.

## Layout

```
include/   esb_regs.h  esb_hw.h  wdsup.h  kicker.h  esbwatch.h
src/       esb_hw.c (6300ESB programming)  wdsup.c (deadline policy)  kicker.c
src/qnx/   esbwatch.c (resource manager)  esb_bus_qnx.c (libpci + mmap)  esbctl.c
sim/       esb_model.c  software model of QEMU's i6300esb (unit tests only)
tests/     test_esb_hw.c  test_wdsup.c  test_integration.c
tools/     qtest_bus.c  qtest_check.c  (drive QEMU's real device from esb_hw.c)
qnx/       Makefile for qcc
docs/      ARCHITECTURE.md  DEMO-SCRIPT.md  STATUS.md  qtest-run.txt
```

## Limits

* The driver targets the 6300ESB as emulated by QEMU. Real 6300ESB hardware
  (an old Intel I/O hub) is not tested.
* Stage 1 is set to "no interrupt", so the timeout is just the sum of two
  equal stages. A stage-1 pre-timeout interrupt (for logging before the reset)
  is future work.
* QEMU 10.0.x masks the stage-1 interrupt field with `0x11`, so the config
  register reads back `0x0001` after writing `0x0003`. This was found by
  `make qtest`. It is harmless here, and current QEMU master uses `0x03`.
* Timing numbers measured under QEMU TCG are emulator numbers, not claims
  about QNX on real hardware.

## License

MIT. See [LICENSE](LICENSE).

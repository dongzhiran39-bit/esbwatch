# Architecture

```
 QNX 8.0 guest                                                    QEMU
 ┌───────────────────────────────────────────────────────┐
 │ control-loop (prio 30)   telemetry (prio 10, -N)      │
 │   devctl(BEAT) every 10 ms    write() every 500 ms    │
 │        │  MsgSend (priority inherited)  │             │
 │        ▼                                ▼             │
 │  /dev/esbwatch  ── esbwatch resource manager ──────── │
 │   io_devctl / io_write → wdsup_beat()                 │
 │   io_close_ocb         → wdsup_close(clean = 'V' seen)│
 │   timer pulse (prio 40, every kick period)            │
 │        → kicker_tick() → wdsup_poll() → esb_ping()    │
 │                                   │                   │
 │  esb_hw.c ── esb_bus ── esb_bus_qnx.c                 │
 │      PCI cfg 0x60/0x68 via pci_device_cfg_*           │      i6300esb
 │      BAR0 0x00/0x04/0x0c via mmap_device_memory ──────┼──▶  stage 1 → stage 2
 └───────────────────────────────────────────────────────┘      → -action watchdog=reset
```

## Layers

1. **`esb_hw.c`: hardware.** Programs the 6300ESB through an `esb_bus` vtable
   with config-space 8/16-bit accessors and BAR0 16/32-bit accessors.
   * Probe writes config `0x60 = 0x0003`: WDT_OUTPUT on (bit 5 = 0), ~1 kHz
     scale, stage-1 interrupt off. It reads the lock register (`0x68`).
     If `LOCK` is set, the timer cannot be stopped until reset, so the driver
     adopts it. Otherwise it disables the timer. It then reads the
     previous-timeout flag (reload register bit 9) and clears it.
   * The timeout is split evenly over the two stages. Ticks per stage are
     `ceil(stage_ns / 983040)`: one tick is 2^15 PCI clocks of 30 ns. With
     20-bit preloads the maximum is 2 061 582 ms.
   * Every write to the timer or reload registers is preceded by the unlock
     sequence `0x80, 0x86` to the reload register. The device honours exactly
     one write after it.
   * `nowayout` sets `LOCK` with `ENABLE`. After that, `stop()` returns
     `-EBUSY`, and the device confirms it by keeping `ENABLE` set.

2. **`wdsup.c`: policy.** Pure functions of time.
   * Clients carry a deadline and an optional NONCRITICAL flag.
   * A beat that arrives after the deadline counts as a miss. A late beat
     cannot rescue a client that a poll would already have failed.
   * A close without the magic `'V'` or `GOODBYE` counts as a crash.
   * The first critical failure latches TRIPPED. Nothing un-trips it except a
     reset, because the system state is unknown after a missed deadline.
   * A 64-entry event ring with an absolute sequence number feeds the console
     log.

3. **`kicker.c`: glue.** On each tick, feed the hardware if
   `wdsup_poll()` allows it. `kicker_worst_reset_latency_ns()` gives the bound.

4. **`esbwatch.c`: QNX integration.** A single-threaded dispatch loop.
   * A periodic `timer_create(CLOCK_MONOTONIC)` sends a `SIGEV_PULSE` at
     the supervisor priority. QNX runs the receiving thread at the pulse's
     priority, so the kick does not wait behind lower-priority work.
   * Client messages arrive at the client's priority.
   * The handlers are short (O(32) work), so a tick waits at most for one
     short handler.
   * The worst observed tick lateness is reported in the status.

## Why the close path matters on QNX

On QNX, `/dev/esbwatch` is a pathname that the resource manager owns. Every
`open()` becomes a connection to `esbwatch`. When a process exits or is
killed, the kernel and the process manager close its connections, and the
resource manager gets `close_ocb` for each one. A crash therefore turns into
a message to the supervisor, with no PID polling and no `/proc` scraping.
The supervisor only needs to know whether the client said goodbye first.

## Timing bound

The client's last beat is at `t`, and it misses its deadline at `t + D`. The
next kicker tick is at most `P` later, and it trips. The last successful kick
was at most `P` before that tick. The hardware fires `H` after the last kick,
where `H = 2 * preload * 983040 ns`. So the reset comes within
`D + P + H` of the last beat. With D = 100 ms, P = 250 ms and H = 4000.97 ms,
the reset is at most 4351 ms after the hang.

* `tests/test_integration.c` asserts this on the software model.
* `tools/qtest_check.c` asserts it on QEMU's own device: 4010 ms measured with
  a 10 ms sampling step.

## Testing strategy

| Level | What runs | What it proves |
|---|---|---|
| `tests/test_esb_hw.c` | driver vs `sim/esb_model.c` | register sequence, access widths, unlock, nowayout, reboot flag, conversions |
| `tests/test_wdsup.c` | policy | deadlines, late beats, crash vs clean close, non-critical, latching, log ring |
| `tests/test_integration.c` | policy + kicker + driver + model, 1 ms virtual steps | no reset in 600 s healthy; hang, crash and non-critical scenarios; the bound |
| `tools/qtest_check.c` | `esb_hw.c` + policy vs **QEMU's i6300esb** under `accel=qtest` | the same register programming works on the device the QNX guest will see; reset timing on QEMU's clock |
| on QNX (TODO) | `esbwatch` + `esbctl` in a QNX 8.0 QEMU guest | libpci discovery, BAR mapping, resmgr, pulses, crash detection, real reset |

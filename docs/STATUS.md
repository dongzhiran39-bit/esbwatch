# Status, verified vs. not yet

Last updated 2026-12-02.

## Verified (on a Linux host)

* `make test`: 183 checks across three test programs, 0 failures. Covered:
  driver register programming against a model of QEMU's i6300esb, the
  supervisor policy, and 600 s of virtual-time integration with the hang,
  crash and non-critical scenarios, plus the reset-latency bound.
* `make qtest`: `src/esb_hw.c` plus the supervisor drives **QEMU 10.0.3's real
  i6300esb device** (`-machine pc,accel=qtest`). 17 of 17 checks pass:
  PCI id, config programming, no reset while fed for 60 s, reset 4001 ms after
  the last kick (expected 4000.97), the previous-reboot flag read and
  cleared, stop, nowayout `-EBUSY`, and hang-to-reset 4010 ms against a
  4360 ms bound. Output is in `docs/qtest-run.txt`.
* QEMU quirk found: in 10.0.3 the config readback of the stage-1 field is
  `0x11`-masked. It is harmless and documented.

## On QNX 8.0 in QEMU (2026-12-02, ~00:30 ET, TCG: /dev/kvm not writable)

Done and observed:

* SDP 8.0 installed headless into `~/qnx800` with QNX Software Center 2.0.4
  (baseline `com.qnx.qnx800`, PCI server/lib, devs-virtio, mkqnximage). The
  license was activated with `-addLicenseKey` + `-activateAll`. The myQNX
  credentials file has been deleted.
* `make -C qnx ARCHES=x86_64` builds `esbwatch` and `esbctl` with qcc
  (gcc 12.2, `-Wall -Wextra`, 0 warnings). aarch64le has not been built yet.
* `mkqnximage --type=qemu --arch=x86_64` image with `-device i6300esb
  -action watchdog=reset` boots under TCG to a shell in about 25 s.
* `pci-tool -v` lists `B000:D05:F00 8086/25ab Intel 6300ESB Watchdog Timer`
  (`docs/evidence/demo-console.log`).
* Bug found and fixed: `pci_device_read_ba()` got a SIGSEGV
  (`docs/evidence/readba-crash-before-fix.log`). The fix is
  `ThreadCtl(_NTO_TCTL_IO)` before the libpci calls. After it, BAR0 = 0xfebf2000
  (size 0x10), memory decode on (command 0x0103), and the mapping works
  (`docs/evidence/esbwatch-start-ok.log`).
* Supervisor on QNX: `/dev/esbwatch` comes up, and clients register over devctl
  (control-loop 200 ms / 20 ms critical, telemetry non-critical). Healthy run
  after 17 s: 69 kicks, 0 withheld. Worst wake-up lateness of the 20 ms control
  loop under TCG: 9.3 ms. The injected hang gives `deadline-miss` and `TRIP` at
  24.512 s, and feeding stops (`docs/evidence/demo-console.log`).

**Open blocker: the hardware reset does not happen.** After `TRIP` (no kicks)
the guest keeps running for more than 10 s. With `esbwatch` frozen by SIGSTOP,
there is still no reset after 30 s (`docs/evidence/sigstop-no-reset.log`). The
enable bit reads back set. The same `esb_hw.c` resets QEMU 10.0.3's i6300esb in
4001 ms under qtest, so the suspicion is that the BAR0 MMIO writes (unlock,
preload, reload) don't reach the device from the QNX guest. The timer would then
run on its power-on preload of about 17 min per stage. This is not verified yet.
Next: rebuild QEMU with i6300esb debug output (or watch its writes through the
gdbstub/monitor), check the access width and offsets, and compare with the qtest
trace. Until this is fixed, the "previous boot ended in a watchdog reset" step
has **not** been demonstrated on QNX.

## Still to do

* [ ] Fix the reset above, then run `tools/demo-scenario.txt` end to end.
* [ ] aarch64le build. Kick lateness with and without `esbctl hog`.
* [ ] Observe that killing a client produces `close_ocb` without the magic.
* [ ] Check whether SDP 8.0 already ships an i6300esb driver.

## Submission checklist (Devpost, due 2026-12-15 14:00 ET)

* [ ] Public GitHub repo with the MIT license detected (About section)
* [ ] Category: Low-level Software
* [ ] Text description, including the "What is QNX-specific" table with file
      references
* [ ] Build and run instructions: QNX 8.0, QEMU x86_64, qcc / SDP 8.0
* [ ] YouTube video under 3 min, public, showing it running on QNX in QEMU
* [ ] Optional: a codelab ("Write a PCI watchdog driver for QNX 8.0 in QEMU")
      for the Best Codelab / Tutorial bonus

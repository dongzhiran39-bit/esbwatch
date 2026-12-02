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

**Hardware reset: working (2026-12-02, ~00:10 ET).** Full demo on stock Debian
QEMU 10.0.13, TCG (`docs/evidence/demo-console.log`): healthy feeding (68 kicks,
0 withheld), then the injected hang, `deadline-miss` and `TRIP` at 24.512 s,
feeding stopped, i6300esb reset (SeaBIOS), and after reboot esbwatch prints
`PREVIOUS BOOT ENDED IN A WATCHDOG RESET`. `cat /dev/esbwatch` shows
`previous boot ended in a watchdog reset`. This run did not time the reset
latency precisely; the bound and the qtest measurement (4001 ms) are above.

Root cause of the earlier "no reset", found by rebuilding QEMU 10.0.3 with
`I6300ESB_DEBUG` (`docs/evidence/qemu-esbdebug-before-fix.log`):

* The BAR0 MMIO was correct: 16-bit `0x80`/`0x86` unlock at 0x0C, 32-bit
  preload `0x7f3` (2035) at 0x00 and 0x04, kick `0x100` at 0x0C. The PCI command
  register was 0x0103, so memory decode was on.
* The config writes were the problem. Through libpci + `pci_hw-Intel_x86.so`,
  `pci_device_cfg_wr16(0x60)` and `pci_device_cfg_wr8(0x68)` reach the device as
  **32-bit** accesses (`addr = 60, data = 3, len = 4`; `addr = 68, data = 2,
  len = 4`). QEMU's `i6300esb_config_write()` only handles `0x60` with `len == 2`
  and `0x68` with `len == 1`. Anything else goes to `pci_default_write_config()`,
  which stores the byte (so the readback check passed) but never sets
  `d->enabled`. The timer therefore never ran.
* Fix (`src/qnx/esb_bus_qnx.c`): on x86, config reads and writes of these
  registers use PCI mechanism #1 (0xCF8/0xCFC) at the exact width, under the
  I/O privilege esbwatch already holds. libpci still does discovery, attach,
  BAR and command-register handling. `esbwatch -L` goes back to libpci config
  access. After the fix QEMU logs `len = 2` / `len = 1`, `restart_timer: stage 1,
  timeout 2000486400` on every kick, then stage 1 expiry, stage 2 expiry and a
  reset when esbwatch is SIGSTOPped
  (`docs/evidence/qemu-esbdebug-sigstop-reset.log`).
* Caveat: direct CF8/CFC access bypasses pci-server's serialisation. That is
  acceptable for this QEMU target, which has an idle pci-server after
  enumeration, but it isn't a general-purpose pattern. Real 6300ESB silicon
  decodes byte lanes and would likely work with the libpci path (`-L`); that is
  untested.

Also built: `make -C qnx` (x86_64 + aarch64le), 0 warnings. The aarch64le
binaries have not been run; there the config path is libpci only.

## Still to do

* [x] Hardware reset and the end-to-end demo (`tools/demo-scenario.txt`).
* [x] aarch64le build (not run).
* [ ] Precise reset-latency timing in the guest. Kick lateness with and without `esbctl hog`.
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

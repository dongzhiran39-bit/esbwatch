# Status, verified vs. not yet

Last updated 2026-12-01.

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

## Toolchain (2026-12-01, 23:30 ET)

* QNX Software Center 2.0.4 installed headless at `~/qnx/qnxsoftwarecenter`
  (EULA accepted with `--agree`). `-testConnections` passes.
* Not installed yet: SDP 8.0. The CLI only takes myQNX credentials as
  `-myqnx.password <pw>` or through `@<options_file>` (one argument per line).
  Without credentials, `-list` fails ("allrepos is null") and no license keys
  are local.
* Ready to run: `../qnx-hosttools/install-sdp.sh`, which reads
  `~/.qnx/myqnx-options`. It runs sync and activate on the licenses, mirrors
  the baseline, installs `com.qnx.qnx800` into `~/qnx800`, then adds the PCI
  server/lib, devs-virtio and mkqnximage packages. Package IDs come from
  QNX's CTI 8.0.5 list (copy in `../qnx-hosttools/`).
* mkqnximage takes extra QEMU options from `local/snippets/qemu_options.custom`
  (see `qemu-image/`).

## Not yet done (needs a QNX Everywhere license and SDP 8.0)

* [ ] Compile `src/qnx/*.c` with `qcc -Vgcc_ntox86_64` and `-Vgcc_ntoaarch64le`.
      The code has only been syntax-checked against hand-written stub headers.
      That catches typos, not API mismatches. Points to check:
      `pci_strerror()` exists; `mmap_device_memory()` flags; the
      `iofunc_*_verify` and `iofunc_*_default` prototypes with a custom OCB;
      `_IO_READ_GET_NBYTES`.
* [ ] Build a QEMU image with `mkqnximage --type=qemu --arch=x86_64` and add
      the binaries. Confirm the file names in `tools/run-qemu.sh` and how
      mkqnximage takes extra QEMU arguments.
* [ ] Check that `pci-server` enumerates 8086:25ab and that BAR0 maps.
* [ ] Run the demo end to end: fed, then hang, then reset, then
      "previous boot ended in a watchdog reset".
* [ ] Measure kick lateness with and without `esbctl hog`. Report the numbers
      as-is (TCG or KVM noted).
* [ ] Check that a killed client produces `close_ocb` without the magic. This
      is expected from QNX semantics, but it has to be observed.
* [ ] Optional: aarch64 `-M virt` with `-device i6300esb`. On that machine
      QEMU has no other watchdog.
* [ ] Check whether SDP 8.0 already ships an i6300esb driver or a `wdtkick`
      recipe for it. If it does, reposition the project around the deadline
      supervision.

## Submission checklist (Devpost, due 2026-12-15 14:00 ET)

* [ ] Public GitHub repo with the MIT license detected (About section)
* [ ] Category: Low-level Software
* [ ] Text description, including the "What is QNX-specific" table with file
      references
* [ ] Build and run instructions: QNX 8.0, QEMU x86_64, qcc / SDP 8.0
* [ ] YouTube video under 3 min, public, showing it running on QNX in QEMU
* [ ] Optional: a codelab ("Write a PCI watchdog driver for QNX 8.0 in QEMU")
      for the Best Codelab / Tutorial bonus

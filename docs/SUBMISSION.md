# Devpost submission: QNX Global Hackathon

Deadline: **Dec 15, 2026, 2:00 PM ET**. Answers for each form field are below.
Items marked **TODO** need an account action: the YouTube upload, the repo
URL once it is public, and pressing Submit.

## Requirements checklist (from qnx.devpost.com and the Official Rules, read 2026-12-02)

| Requirement | Where it comes from | Status |
|---|---|---|
| Public code repo on **GitHub, GitLab or Bitbucket**, with all source, assets and build and run instructions, showing it genuinely builds for or runs on QNX 8.0 | Overview "What to Submit", Rules §6 | Repo ready locally; **TODO** publish as `dongzhiran39-bit/esbwatch` |
| Open-source **license file detectable at the top of the repo page (About section)** | same | `LICENSE` (MIT, Copyright 2026 Chiyin Dong) at the repo root; GitHub detects MIT |
| Text description of features and functionality | same | below |
| Demo video **under 3 minutes**, showing the project functioning on its device, **uploaded to YouTube and made public**, link on the form, no third-party trademarks or copyrighted music without permission | same; Rules: "must be uploaded to and made publicly visible on YouTube" | `docs/demo/esbwatch-demo.mp4`, 2:39.7, own narration (TTS), no music. **TODO** upload to YouTube as Public. Vimeo and other hosts are **not** accepted |
| Build and run instructions naming the **QNX version, target (hardware or QEMU), toolchain** | same | README "Build and run": QNX SDP 8.0, QEMU x86_64, qcc / gcc 12.2 |
| **One category** selected on the form | same | Low-level Software |
| Evidence of QNX use, naming files, functions and output | "Evidence of QNX use" | below plus the README table |
| New, or significantly updated after Nov 2, 2026 | Rules "New & Existing" | All commits are from Dec 1–2, 2026 |
| English | Rules "Language Requirements" | yes |
| Free access for judges for testing until judging ends | Rules "Testing" | public repo, MIT |
| Codelab URL (only for the Best Codelab bonus) | form field | optional, not done |

Category note: the rules describe Low-level Software as "board support
components or device drivers built with the QNX Driver Development Kit".
esbwatch is a PCI device driver and resource manager built with SDP 8.0's
`qcc`, libpci (`pci-server` client API) and the iofunc/resmgr framework. It
does not use DDK sample code. If that wording turns out to be a problem, the
fallback category is Robotics & Medical, which fits the deadline-supervision
story.

## Form fields

**Project name:** esbwatch

**Elevator pitch / tagline (≤200 chars):**
A QNX 8.0 watchdog driver that feeds the Intel 6300ESB only while every critical task meets its deadline. A hang or crash means a guaranteed hardware reset within a computable bound.

**Category:** Low-level Software

**Repository URL:** https://github.com/dongzhiran39-bit/esbwatch (**TODO** confirm it is public)

**Video demo link:** **TODO** the YouTube URL of `docs/demo/esbwatch-demo.mp4` (Public)

**Built with (tags):** qnx, qnx-8.0, c, qcc, libpci, resource-manager, qemu, i6300esb, watchdog, python, ffmpeg

**Thumbnail / gallery:** frames from the video: title slide, architecture slide, and the
console frames with `TRIP` and `PREVIOUS BOOT ENDED IN A WATCHDOG RESET`.

**Codelab URL:** (blank)

**Was the project new or significantly updated during the period?** New. It was
written from scratch between Dec 1 and Dec 2, 2026 (see the git history).

### About the project (description field, markdown)

#### Inspiration
A watchdog that a timer kicks only proves that the scheduler runs. The failure
that hurts a robot arm or an infusion pump is the opposite: the OS is fine,
but one control task is stuck on a lock while the watchdog stays fed. We
wanted the hardware watchdog to watch *the tasks that matter*.

#### What it does
`esbwatch` is a QNX 8.0 driver plus resource manager for the Intel 6300ESB PCI
watchdog (8086:25ab, emulated by QEMU's `-device i6300esb`).

- Critical tasks open `/dev/esbwatch`, register a deadline with `devctl()`, and
  send heartbeats.
- A high-priority (`SCHED_FIFO`) timer pulse kicks the hardware **only if every
  critical client is on time**. Non-critical clients are logged only.
- A missed deadline, or a close of `/dev/esbwatch` without the magic `'V'` (QNX
  closes a dead process's connections, so a crash shows up), **trips** the
  supervisor. The trip latches, kicking stops, and the 6300ESB resets the
  machine.
- Worst-case reset ≤ deadline + kick period + hardware timeout (for example
  200 + 250 + 4000 ms). The bound is checked in the tests.
- After the reboot it reads the chip's timeout flag and reports "previous boot
  ended in a watchdog reset". The same flag is in `cat /dev/esbwatch` and
  `esbctl status`.
- `esbctl` is the client and fault injector: periodic task with
  `clock_nanosleep(TIMER_ABSTIME)`, `--hang-after`, `--crash-after`,
  `--spin-after`, and a CPU `hog` at a chosen priority.

#### How we built it
- The portable C11 core (`src/esb_hw.c` register programming, `src/wdsup.c`
  deadline policy, `src/kicker.c`) sits on a small bus vtable, so the same code
  runs:
  - against a software model (183 unit and virtual-time checks, `make test`);
  - against **QEMU's real i6300esb device model through qtest** (17/17 checks,
    reset measured 4001 ms after the last kick against an expected 4000.97 ms);
  - on QNX 8.0 through libpci and `mmap_device_memory()` (`src/qnx/esb_bus_qnx.c`).
- The QNX side (`src/qnx/esbwatch.c`): `resmgr_attach`, iofunc with a custom
  OCB, `devctl` commands (`include/esbwatch.h`), `io_close_ocb` crash
  detection, `timer_create` + `SIGEV_PULSE` into the dispatch loop.
- Built with SDP 8.0 `qcc` for x86_64 and aarch64le (`qnx/Makefile`).
- The image is built with `mkqnximage` (snippets in `qemu-image/`).
- A host tool (`tools/qnx_console.py`) boots the image headless on the serial
  console, runs `tools/demo-scenario.txt` and logs everything to
  `docs/evidence/`.

#### Challenges we ran into
- **`pci_device_read_ba()` crashed with SIGSEGV.** The x86 PCI hardware module
  touches I/O ports, so the driver needs `ThreadCtl(_NTO_TCTL_IO)` first.
- **The reset never came.** All register readbacks looked right. We rebuilt
  QEMU with `I6300ESB_DEBUG` and found:
  - The BAR0 MMIO (unlock 0x80/0x86, 32-bit preloads, kick) was correct.
  - libpci delivered the 8-bit and 16-bit config writes to 0x60/0x68 as
    **32-bit** accesses, and QEMU's model only acts on exact-width ones.
  - So the enable bit was stored and read back, but the timer never started.
  - The fix writes those two registers at exact width through 0xCF8/0xCFC on
    x86 (`esbwatch -L` keeps the libpci path).
  - Logs: `docs/evidence/qemu-esbdebug-before-fix.log` and
    `qemu-esbdebug-sigstop-reset.log`.

#### Accomplishments that we're proud of
- An end-to-end demo on QNX 8.0: healthy feeding, an injected hang,
  `deadline-miss`, `TRIP`, a hardware reset, then the "previous boot ended in a
  watchdog reset" report after the reboot (`docs/evidence/demo-console.log`,
  `docs/evidence/demo.cast`).
- The driver logic was validated against QEMU's actual device model, not only
  our own model of it.

#### What we learned
A register that reads back what you wrote doesn't prove the device acted on
it. Under QNX, the access width of PCI config cycles depends on the hardware
module.

#### What's next
- Run on physical 6300ESB-class hardware and on aarch64 `-M virt`.
- A stage-1 pre-timeout interrupt for a last log entry.
- Measured kick-lateness numbers under load on real hardware.
- A codelab: "Write a PCI watchdog driver for QNX 8.0 in QEMU".

#### Honest limits
The demo runs on QEMU's *emulated* 6300ESB (TCG), not physical hardware. Timing
numbers measured under emulation are emulator numbers. The aarch64le binaries
compile but have not been run.

### Evidence of QNX use (for reviewers)
| What | Where |
|---|---|
| QNX PCI server API, I/O privilege, device memory mapping | `src/qnx/esb_bus_qnx.c` (`pci_device_find/attach/read_ba/read_cmd`, `ThreadCtl(_NTO_TCTL_IO)`, `mmap_device_memory`) |
| Resource manager and devctl | `src/qnx/esbwatch.c`, `include/esbwatch.h` |
| qcc build files | `qnx/Makefile` |
| QNX system image config | `qemu-image/local/snippets/*.custom` (mkqnximage) |
| Running on QNX 8.0 | `docs/evidence/demo-console.log` (`uname`: QNX 8.0.0 x86pc; `pci-tool -v` lists 8086/25ab; full trip and reset) |

### Build and run instructions (form field)
QNX SDP 8.0 (QNX Everywhere). Target: QEMU x86_64 (`-device i6300esb -action
watchdog=reset`, TCG or KVM). Toolchain: SDP 8.0 `qcc` (gcc 12.2). Steps:

1. `source ~/qnx800/qnxsdp-env.sh`
2. `make -C qnx`
3. `cd qemu-image && mkqnximage --type=qemu --arch=x86_64 --graphics=no --noprompt --build`
4. `python3 tools/qnx_console.py qemu-image demo.log tools/demo-scenario.txt`

Host tests need no QNX: `make test`. The details are in README.md.

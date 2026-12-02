# Demo video script (target 2:45, hard limit < 3:00)

The rules say the video must show the project working on the device it was
built for. Every shot from 0:20 to 2:25 is therefore the **QNX 8.0 guest in
QEMU**. Record only after the QNX build works (see STATUS.md). Use no
third-party music or logos. QEMU and QNX appear only as terminal text.

Layout: left pane is the QEMU serial console (QNX shell); right pane is a
host terminal showing the QEMU command line.

| Time | Screen | Voice-over |
|---|---|---|
| 0:00–0:20 | Title card: "esbwatch: the watchdog that knows if your control loop is alive" | "A watchdog that only checks that the OS still runs misses the failure that hurts. One task hangs while the kernel stays perfectly healthy. esbwatch drives the hardware watchdog on QNX 8.0 and feeds it only while your critical tasks meet their deadlines." |
| 0:20–0:40 | Host pane: `tools/run-qemu.sh out reset`, highlighting `-device i6300esb -action watchdog=reset`. QNX boots. | "This is QNX 8.0 on QEMU, x86_64, with QEMU's Intel 6300ESB watchdog attached. If it fires, QEMU resets the machine." |
| 0:40–1:00 | `esbwatch -t 4000 -k 250 -p 40 &`, showing the BAR0 address and "ready" line; then `pidin -p esbwatch` (priority 40). | "esbwatch finds the device through the QNX PCI server, maps its registers, and starts a 4-second hardware timeout. A timer pulse at priority 40 decides every 250 ms whether to kick." |
| 1:00–1:25 | `esbctl run control-loop 100 10 -p 30 &` and `esbctl run telemetry 2000 500 -N &`, then `cat /dev/esbwatch` twice: beats increase, worst gap ~10 ms. | "A 100 Hz control loop registers a 100 ms deadline and sends a heartbeat each cycle over QNX message passing. Telemetry is marked non-critical. The status page is just a file you can cat." |
| 1:25–1:45 | `esbctl hog -p 10 -s 15 &`, then `cat /dev/esbwatch`: worst kick lateness stays small and the control loop is still ok. | "A CPU hog at priority 10 does not delay the kicker or the control loop. That is the QNX priority scheduler at work." (Say this only if the measured numbers on screen show it.) |
| 1:45–2:10 | Kill telemetry (`slay esbctl` for that PID, or start it with `--crash-after`). The console shows `abnormal-close telemetry`; the machine keeps running. Then start a new control loop with `--hang-after 5` (or `slay -s STOP` the running one). Console: `deadline-miss control-loop`, `TRIP`, "feeding stopped". | "Losing telemetry is logged, nothing more. Now the control loop hangs. It is alive but stuck. The supervisor sees the missed deadline, latches, and stops feeding the hardware." |
| 2:10–2:25 | About 4 s later QEMU resets the guest. QNX boots, `esbwatch` starts: "PREVIOUS BOOT ENDED IN A WATCHDOG RESET". | "Four seconds later the hardware resets the machine. Hang to reset is bounded at deadline plus kick period plus hardware timeout, 4.35 seconds here. After the reboot the driver reads the 6300ESB flag and reports why the last boot ended." |
| 2:25–2:45 | Host pane: `make test && make qtest` output with "ALL PASSED"; then the repository tree. | "The same driver code is tested on Linux against QEMU's own watchdog model through qtest, including that timing bound. It is MIT-licensed, with build steps for QNX SDP 8.0 on x86_64 and aarch64." |

Recording notes
* Use a 1920x1080 terminal at 16 pt or larger, with no notifications.
* Do the full run once off camera first. Note the real lateness numbers and
  only say what the screen shows.
* If KVM is not available, TCG timing is slower. Say "under emulation" when
  showing any latency number.
* Upload to YouTube as public, then put the link in the Devpost form.

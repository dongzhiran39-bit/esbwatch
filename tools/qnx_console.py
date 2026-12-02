#!/usr/bin/env python3
"""Drive a QNX 8.0 QEMU guest over its serial console and log everything.

usage: qnx_console.py <image-dir> <logfile> <scenario.txt>
scenario lines:
  expect <regex> [timeout_s]   wait for regex in console output
  send <text>                  type text + newline
  sleep <s>
  note <text>                  write a host-side marker into the log
Optional: CAST=<file> also records an asciinema v2 cast (console output with
timestamps; notes become "m" marker events) for rendering the demo video.
Boots: qemu-system-x86_64 (TCG unless /dev/kvm is writable) with the
disk/ifs from mkqnximage plus output/build/qemu_options
(-device i6300esb -action watchdog=reset). Host tool, MIT.
"""
import os, re, select, subprocess, sys, time

img, logf, scen = sys.argv[1:4]
qopts = open(os.path.join(img, "output/build/qemu_options")).read().split()
accel = ["-enable-kvm", "-cpu", "host"] if os.access("/dev/kvm", os.W_OK) else ["-accel", "tcg", "-cpu", "max"]
qemu = os.environ.get("QEMU", "qemu-system-x86_64")
datadir = ["-L", os.environ["QEMU_DATADIR"]] if os.environ.get("QEMU_DATADIR") else []
cmd = [qemu, *datadir, "-smp", "2", *accel, "-m", "1G",
       "-drive", f"file={img}/output/disk-qemu.vmdk,if=ide,id=drv0",
       "-kernel", f"{img}/output/ifs.bin", "-nographic", "-serial", "mon:stdio",
       "-object", "rng-random,filename=/dev/urandom,id=rng0", "-device", "virtio-rng-pci,rng=rng0",
       *qopts]
log = open(logf, "w", buffering=1)
t0 = time.time()
import json
cast = open(os.environ["CAST"], "w", buffering=1) if os.environ.get("CAST") else None
if cast:
    cast.write(json.dumps({"version": 2, "width": 100, "height": 30, "timestamp": int(t0)}) + "\n")
def w(s, kind="o"):
    log.write(s)
    if cast:
        cast.write(json.dumps([round(time.time() - t0, 3), kind, s]) + "\n")
w(f"# host: {time.strftime('%Y-%m-%d %H:%M:%S %Z')}\n# QEMU command: {' '.join(cmd)}\n")
p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, bufsize=0)
buf = ""
def pump(timeout):
    global buf
    r, _, _ = select.select([p.stdout], [], [], timeout)
    if r:
        d = p.stdout.read1(65536) if hasattr(p.stdout, "read1") else os.read(p.stdout.fileno(), 65536)
        if not d:
            return False
        s = d.decode("utf-8", "replace")
        buf += s
        w(s)
    return True
def expect(rx, to):
    global buf
    end = time.time() + to
    pat = re.compile(rx)
    while time.time() < end:
        m = pat.search(buf)
        if m:
            buf = buf[m.end():]
            return True
        if not pump(0.2):
            break
    w(f"\n# [host +{time.time()-t0:.1f}s] TIMEOUT waiting for /{rx}/\n")
    return False
ok = True
for line in open(scen):
    line = line.rstrip("\n")
    if not line or line.startswith("#"):
        continue
    op, _, arg = line.partition(" ")
    if op == "expect":
        parts = arg.rsplit(" ", 1)
        rx, to = (parts[0], float(parts[1])) if len(parts) == 2 and parts[1].replace(".", "").isdigit() else (arg, 60)
        if not expect(rx, to):
            ok = False
            break
    elif op == "send":
        p.stdin.write((arg + "\n").encode()); p.stdin.flush()
        pump(0.1)
    elif op == "sleep":
        end = time.time() + float(arg)
        while time.time() < end:
            pump(0.2)
    elif op == "note":
        w(f"\n# [host +{time.time()-t0:.1f}s] {arg}\n", "m")
w(f"\n# [host +{time.time()-t0:.1f}s] scenario {'completed' if ok else 'FAILED'}\n")
p.kill(); p.wait()
sys.exit(0 if ok else 1)

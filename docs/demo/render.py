#!/usr/bin/env python3
"""Render the esbwatch demo video from the real QEMU console cast + TTS clips."""
import json, subprocess, wave, os, re, sys
import pyte
from PIL import Image, ImageDraw, ImageFont

W, H, FPS = 1280, 720, 30
CAST = "../evidence/demo.cast"
MONO = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
MONOB = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf"
SANS = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
SANSB = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
f = lambda p, s: ImageFont.truetype(p, s)
BG = (16, 20, 28); FG = (220, 226, 232); ACC = (255, 196, 64); RED = (255, 99, 99); GRN = (110, 220, 140); DIM = (130, 140, 155)

tts = json.load(open("build/tts.json"))
GAP, LEAD, TAIL = 0.33, 0.45, 0.6

# ---- audio + subtitle timeline ----
for it in (i for s in tts for i in s["items"]):
    wv = it["file"].replace(".mp3", ".wav")
    if not os.path.exists(wv):
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", it["file"], "-ar", "24000", "-ac", "1", wv], check=True)
    it["wav"] = wv
RATE = 24000
pcm = bytearray(); subs = []; segt = {}
def sil(sec): pcm.extend(b"\0\0" * int(sec * RATE))
t = 0.0
for s in tts:
    start = t; sil(LEAD); t += LEAD
    for k, it in enumerate(s["items"]):
        with wave.open(it["wav"]) as r: fr = r.readframes(r.getnframes()); n = r.getnframes()
        d = n / RATE
        subs.append((t, t + d, it["text"])); pcm.extend(fr); t += d
        if k < len(s["items"]) - 1: sil(GAP); t += GAP
    sil(TAIL); t += TAIL
    segt[s["name"]] = (start, t)
TOTAL = t
with wave.open("build/voice.wav", "wb") as o:
    o.setnchannels(1); o.setsampwidth(2); o.setframerate(RATE); o.writeframes(bytes(pcm))
SUBFIX = [("slash dev slash esbwatch", "/dev/esbwatch"), ("6300 ESB", "6300ESB"), ("eight and sixteen bit", "8- and 16-bit"),
          ("thirty-two bit", "32-bit"), ("four second", "4-second"), ("twenty seconds", "20 seconds")]
def ts(x): return f"{int(x//3600):02d}:{int(x%3600//60):02d}:{int(x%60):02d},{int(round((x%1)*1000)):03d}"
with open("build/subs.srt", "w") as o:
    for i, (a, b, txt) in enumerate(subs, 1):
        for k, v in SUBFIX: txt = txt.replace(k, v)
        o.write(f"{i}\n{ts(a)} --> {ts(b)}\n{txt}\n\n")

# ---- cast ----
ev = [json.loads(l) for l in open(CAST)][1:]
marks = [(e[0], e[2]) for e in ev if e[1] == "m"]
def mark(sub):
    for tm, txt in marks:
        if sub in txt: return tm
    raise SystemExit("marker not found: " + sub)
def first(rx, after=0):
    acc = ""
    for e in ev:
        if e[0] < after: continue
        acc += e[2]
        if re.search(rx, acc): return e[0]
    raise SystemExit("not found " + rx)
t_start = mark("start esbwatch"); t_fed = mark("fed: status"); t_wait = mark("waiting for the injected hang")
t_reset = mark("QEMU reset the guest"); t_prev = first(r"PREVIOUS BOOT ENDED", t_reset)
t_end = ev[-1][0]
WIN = {"boot": (0.0, t_start), "start": (t_start, t_fed), "status": (t_fed, t_wait),
       "hang": (t_wait, t_reset + 1.5), "reboot": (t_reset + 1.5, min(t_prev + 6, t_end))}
CAP = {"boot": "Boot QNX 8.0 in QEMU · pci-server enumerates the i6300ESB (8086:25ab)",
       "start": "Start esbwatch (/dev/esbwatch) · register a critical control loop + non-critical telemetry",
       "status": "Healthy: every kick delivered, 0 withheld",
       "hang": "Injected hang → deadline miss → TRIP → feeding stops → hardware reset",
       "reboot": "Reboot · esbwatch reads the chip's timeout flag"}
COLS, ROWS = 100, 24
scr = pyte.Screen(COLS, ROWS); strm = pyte.Stream(scr); evi = 0
fm, fmb = f(MONO, 18), f(MONOB, 18)
CW = fm.getbbox("M")[2]; LH = 22
def feed_until(ct):
    global evi
    ch = False
    while evi < len(ev) and ev[evi][0] <= ct:
        if ev[evi][1] == "o": strm.feed(ev[evi][2].replace("\n", "\r\n").replace("\r\r\n", "\r\n"))
        evi += 1; ch = True
    return ch
def hl(line):
    if re.search(r"TRIP|PREVIOUS BOOT|previous boot ended|HANG injected|deadline-miss|feeding stopped", line): return ACC
    if re.search(r"8086/25ab|6300ESB", line): return GRN
    if "SeaBIOS" in line: return RED
    if line.startswith("# [host"): return DIM
    return FG
def term_frame(name, speed):
    im = Image.new("RGB", (W, H), BG); d = ImageDraw.Draw(im)
    d.rectangle([0, 0, W, 46], fill=(28, 34, 46))
    d.text((16, 12), CAP[name], font=f(SANSB, 19), fill=FG)
    if speed > 1.3:
        b = f"▶▶ {speed:.1f}× speed"; d.rounded_rectangle([W - 190, 9, W - 14, 37], 8, fill=(70, 50, 10)); d.text((W - 178, 12), b, font=f(SANSB, 17), fill=ACC)
    d.text((16, 52), "Real run · QNX 8.0 on QEMU x86_64 (TCG) · emulated Intel 6300ESB, not physical hardware", font=f(SANS, 14), fill=DIM)
    d.rectangle([0, 640, W, H], fill=(10, 12, 18))
    x0, y0 = (W - COLS * CW) // 2, 76
    for r in range(ROWS):
        line = "".join(scr.buffer[r][c].data for c in range(COLS)).rstrip()
        if line: d.text((x0, y0 + r * LH), line, font=fmb if hl(line) == ACC else fm, fill=hl(line))
    return im

# ---- slides ----
def slide(name):
    im = Image.new("RGB", (W, H), BG); d = ImageDraw.Draw(im)
    if name == "title":
        d.text((90, 210), "esbwatch", font=f(SANSB, 84), fill=FG)
        d.text((94, 320), "Deadline-supervised hardware watchdog for QNX 8.0", font=f(SANS, 34), fill=ACC)
        d.text((94, 380), "Intel 6300ESB PCI driver + resource manager · Low-level Software", font=f(SANS, 24), fill=DIM)
        d.text((94, 600), "Jerry Dong · QNX Global Hackathon 2026", font=f(SANS, 22), fill=DIM)
    elif name == "arch":
        d.text((60, 40), "Feed the hardware only while every critical task is on time", font=f(SANSB, 32), fill=FG)
        bx = lambda x, y, w, h, t, c: (d.rounded_rectangle([x, y, x + w, y + h], 14, outline=c, width=3), [d.text((x + 18, y + 14 + i * 30), s, font=f(SANS, 22), fill=FG) for i, s in enumerate(t.split("\n"))])
        bx(60, 140, 330, 120, "control-loop (critical)\ndeadline 200 ms\nheartbeat every 20 ms", GRN)
        bx(60, 300, 330, 120, "telemetry (non-critical)\nfailures logged only", DIM)
        bx(480, 190, 360, 190, "esbwatch\nQNX resource manager\n/dev/esbwatch (devctl)\nkick timer: SIGEV_PULSE\nSCHED_FIFO", ACC)
        bx(930, 220, 300, 130, "Intel 6300ESB\nPCI 8086:25ab\n2-stage timer → reset", RED)
        for y in (200, 360): d.line([390, y, 480, 285], fill=DIM, width=3)
        d.line([840, 285, 930, 285], fill=ACC, width=4); d.text((850, 250), "kick", font=f(SANS, 20), fill=ACC)
        d.text((60, 480), "Hang, spin or crash (close without magic 'V') → TRIP (latched) → no more kicks", font=f(SANS, 24), fill=FG)
        d.text((60, 530), "Worst-case reset  ≤  deadline + kick period + hardware timeout", font=f(SANSB, 26), fill=ACC)
        d.text((60, 580), "e.g. 200 ms + 250 ms + 4000 ms = 4.45 s, computable before deployment", font=f(SANS, 22), fill=DIM)
    elif name == "bug":
        d.text((60, 40), "The bug: the reset never came", font=f(SANSB, 34), fill=FG)
        d.text((60, 100), "QEMU rebuilt with I6300ESB_DEBUG. MMIO unlock/preload/kick were correct, but config space:", font=f(SANS, 21), fill=DIM)
        d.text((60, 150), "before (libpci cfg_wr8/16 → dword access)", font=f(SANSB, 22), fill=RED)
        d.text((80, 188), "i6300esb_config_write: addr = 60, data = 3, len = 4\ni6300esb_config_write: addr = 68, data = 2, len = 4", font=f(MONO, 20), fill=FG)
        d.text((80, 250), "QEMU handles 0x60 only if len == 2, 0x68 only if len == 1 → enable bit stored, timer never started", font=f(SANS, 19), fill=DIM)
        d.text((60, 310), "after (exact-width 0xCF8/0xCFC config access on x86)", font=f(SANSB, 22), fill=GRN)
        d.text((80, 348), "i6300esb_config_write: addr = 60, data = 3, len = 2\ni6300esb_config_write: addr = 68, data = 2, len = 1\ni6300esb_restart_timer: stage 1, timeout 2000486400", font=f(MONO, 20), fill=FG)
        d.text((60, 470), "Lesson: a register reading back what you wrote does not mean the device acted on it.", font=f(SANS, 23), fill=ACC)
        d.text((60, 515), "Evidence: docs/evidence/qemu-esbdebug-before-fix.log, qemu-esbdebug-sigstop-reset.log", font=f(SANS, 19), fill=DIM)
    elif name == "outro":
        d.text((90, 170), "esbwatch", font=f(SANSB, 64), fill=FG)
        for i, s in enumerate(["MIT licensed · github.com/dongzhiran39-bit/esbwatch",
                               "183 host unit checks · 17/17 qtest checks vs QEMU's real i6300esb",
                               "Built with qcc (SDP 8.0) for x86_64 and aarch64le",
                               "Shown on QEMU's emulated 6300ESB; not yet tested on physical hardware"]):
            d.text((94, 280 + i * 48), s, font=f(SANS, 26), fill=ACC if i == 0 else FG)
    return im

# ---- encode ----
order = [s["name"] for s in tts]
ff = subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", str(FPS), "-i", "-",
                       "-i", "build/voice.wav", "-vf", "subtitles=build/subs.srt:force_style='FontName=DejaVu Sans,FontSize=15,PrimaryColour=&H00FFFFFF,OutlineColour=&H00000000,BorderStyle=3,Outline=1,Shadow=0,MarginV=18'",
                       "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "20", "-preset", "medium", "-c:a", "aac", "-b:a", "128k", "-shortest", "esbwatch-demo.mp4"], stdin=subprocess.PIPE)
nframes = int(TOTAL * FPS) + 1
cache = None; curseg = None
for fi in range(nframes):
    tt = fi / FPS
    seg = next(n for n in order if segt[n][0] <= tt < segt[n][1] + 1e-9) if tt < TOTAL else order[-1]
    a, b = segt[seg]
    if seg in WIN:
        c0, c1 = WIN[seg]; sp = (c1 - c0) / (b - a)
        if curseg != seg and evi > 0 and ev[evi - 1][0] > c0: pass
        ch = feed_until(c0 + (tt - a) * sp)
        if ch or cache is None or curseg != seg: cache = term_frame(seg, sp).tobytes()
    elif curseg != seg:
        cache = slide(seg).tobytes()
    curseg = seg
    ff.stdin.write(cache)
ff.stdin.close(); ff.wait()
print("total", round(TOTAL, 1), "s; windows", {k: (round(v[0], 1), round(v[1], 1)) for k, v in WIN.items()})

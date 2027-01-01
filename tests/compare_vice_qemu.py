#!/usr/bin/env python3
"""Compare a C64 PRG between VICE (reference) and QEMU (this project).

Both emulators run the same program with the same scripted keystrokes
and take screenshots at the same checkpoints.  The runs are aligned on
a *stage* of the program (the text "PRESS ANY KEY TO GO ON" on the C64
screen = t0) instead of raw wall time, and every checkpoint is
scheduled on the emulator's own C64 clock, so the pairs stay
comparable even when the two run at different speeds.

VICE (reference emulator):
  x64sc with -remotemonitor (text monitor protocol over TCP), the PRG
  loaded by direct RAM injection (-autostartprgmode 1, no drive ROM
  needed), keys queued with the monitor command "keybuf", screenshots
  with "screenshot" (BMP, converted to PNG by ffmpeg).  A VICE window
  opens on $DISPLAY.  The remote monitor pauses the emulation while a
  command is processed; every command batch therefore ends with "x"
  (leave monitor = resume execution).

QEMU (this project):
  Same invocation as tests/e2e_c64.py: boot, "load" + "RUN" over the
  serial mirror, keys typed into the C64, screenshots via the QEMU
  monitor "screendump".  QEMU never pauses, the frame rate printed by
  "c64 fps" scales the checkpoint schedule.

Usage:
  python3 tests/compare_vice_qemu.py bubble_bobble
  python3 tests/compare_vice_qemu.py bubble_bobble \
      --keys 0:space,8:s,12:u,16:p --shots 0,10,20,30,40,50,60

Output (default /tmp/opencode/compare/<prg>/):
  vice/tNNN.png   checkpoint NNN seconds after t0 under VICE
  qemu/tNNN.png   same checkpoint under QEMU
  index.md        side-by-side table with links to the image pairs
  vice.log        x64sc log
"""

import argparse
import glob
import os
import re
import shutil
import socket
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from e2e_c64 import Chan, free_port, ppm_to_png  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
PAL_HZ = 50.0            # C64 frames per second (PAL)
STAGE_TEXT = "PRESS ANY KEY"


# ---------------------------------------------------------------- helpers

def decode_screen(data):
    """C64 screen codes (bit 7 = reverse video) to printable text."""
    out = []
    for c in data:
        c &= 0x7F
        if c < 0x20:
            c += 0x40
        out.append(chr(c) if 0x20 <= c < 0x7F else " ")
    return "".join(out)


def parse_keys(spec):
    """'0:space,8:s' -> [(0.0, ' '), (8.0, 's')]"""
    keys = []
    for part in spec.split(","):
        part = part.strip()
        if not part:
            continue
        if ":" in part:
            rel, ch = part.split(":", 1)
        else:
            rel, ch = part, "space"
        keys.append((float(rel), " " if ch == "space" else ch))
    return keys


def serial_tail(ser, n=500):
    """Last part of the serial buffer as one line (for error messages)."""
    return " ".join(ser.text(max(0, len(ser.buf) - n)).split())


def hex_screen_bytes(dump):
    """Raw screen codes of a 'c64 screen hex' dump (1000 bytes)."""
    m = re.search(r"screen:\n(.*?)(?:\ncolors:|\Z)",
                  dump.replace("\r\n", "\n").replace("\r", "\n"), re.S)
    if not m:
        return b""
    hexbytes = re.findall(r"\b[0-9a-fA-F]{2}\b", m.group(1))
    return bytes(int(h, 16) for h in hexbytes[:1000])


def hex_screen_text(dump):
    """Text of a 'c64 screen hex' dump.

    screenChar() of the shell only understands standard screen codes
    ($00-$3f) and prints '.' for the raw ASCII letters ($41+) that
    cracktros store directly, so the raw bytes are decoded here - the
    same way as the VICE monitor dump.
    """
    return decode_screen(hex_screen_bytes(dump))


def parse_stopwatch(text):
    """Last column of the VICE 'r' answer = cycle counter."""
    for line in text.splitlines():
        toks = line.split()
        if toks and re.fullmatch(r"[0-9a-f]{4}", toks[0].lstrip(".;")):
            try:
                return int(toks[-1])
            except ValueError:
                return None
    return None


def ensure_xkey():
    """Build the XTEST typer (tests/xkey.c) if it is not up to date."""
    src = Path(__file__).resolve().parent / "xkey.c"
    dst = Path("/tmp/opencode/xkey")
    if dst.exists() and dst.stat().st_mtime >= src.stat().st_mtime:
        return dst
    libs = sorted(glob.glob("/usr/lib/*/libXtst.so*"))
    if not libs:
        raise RuntimeError("libXtst.so not found - cannot type into VICE")
    dst.parent.mkdir(parents=True, exist_ok=True)
    r = subprocess.run(["gcc", "-O2", "-o", str(dst), str(src), libs[0], "-lX11"],
                       capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError("building xkey failed: %s" % r.stderr.strip())
    return dst


def type_key(xkey, ch):
    """Type one character into the VICE window via XTEST.

    The monitor's "keybuf" only fills the KERNAL keyboard buffer
    ($0277); the cracktro reads the matrix directly, so fake *real*
    key presses are needed - while the emulation is running.
    """
    r = subprocess.run([str(xkey), ch], capture_output=True, text=True,
                       timeout=15)
    if r.returncode != 0:
        raise RuntimeError("xkey failed: %s" % (r.stderr.strip() or r.stdout))


# ------------------------------------------------------------------- VICE

class Vice:
    """x64sc with the text remote monitor."""

    def __init__(self, prg, port, outdir):
        if not shutil.which("x64sc"):
            raise RuntimeError("x64sc not found - install VICE for the reference run")
        home = outdir / "vice-home"
        (home / ".local" / "share" / "vice").mkdir(parents=True, exist_ok=True)
        for src, dst in (("kernal.bin", "kernal-901227-01.bin"),
                         ("basic.bin", "basic-901226-01.bin"),
                         ("chargen.bin", "chargen-901225-01.bin")):
            shutil.copyfile(ROOT / "roms" / src, home / ".local" / "share" / "vice" / dst)
        self.logf = open(outdir / "vice.log", "w")
        self.proc = subprocess.Popen(
            ["x64sc", "-default", "+confirmonexit", "-sounddev", "dummy",
             "-kernal", str(ROOT / "roms" / "kernal.bin"),
             "-basic", str(ROOT / "roms" / "basic.bin"),
             "-chargen", str(ROOT / "roms" / "chargen.bin"),
             "-remotemonitor", "-remotemonitoraddress", "127.0.0.1:%d" % port,
             "-autostartprgmode", "1", "-autostart", str(prg)],
            env=dict(os.environ, HOME=str(home)),
            stdout=self.logf, stderr=subprocess.STDOUT)
        self.port = port
        self.s = None
        self.t_resume = 0.0
        self.t0 = time.time()
        self._connect()

    def _connect(self):
        """Wait for the monitor port and verify the link (VICE may reset
        an early connection while it is still initialising).  The first
        connection comes late on purpose: connecting pauses the
        emulation and must not interrupt the autostart key sequence."""
        wait = 10.0 - (time.time() - self.t0)
        if wait > 0:
            time.sleep(wait)
        deadline = time.time() + 30
        last_err = None
        while time.time() < deadline:
            if self.proc.poll() is not None:
                raise RuntimeError("x64sc exited %d - see vice.log" % self.proc.returncode)
            try:
                if self.s is None:
                    self.s = socket.create_connection(("127.0.0.1", self.port), 2.0)
                    self.s.settimeout(3)
                self.s.sendall(b"r\n")
                data = self._drain(2.0)
                if b"STOPWATCH" in data:
                    return
                last_err = "no answer: %r" % data[:80]
            except OSError as e:
                last_err = str(e)
                try:
                    if self.s:
                        self.s.close()
                except OSError:
                    pass
                self.s = None
            time.sleep(2.0)
        raise RuntimeError("VICE monitor link failed (%s)" % last_err)

    def _drain(self, seconds):
        data = b""
        end = time.time() + seconds
        while time.time() < end:
            try:
                self.s.settimeout(max(0.1, end - time.time()))
                chunk = self.s.recv(65536)
                if not chunk:
                    break
                data += chunk
            except (socket.timeout, OSError):
                break
        return data

    def _cmd(self, text, wait=0.5):
        """One monitor command; pauses the emulation while executed."""
        self.t_cmd = time.time()               # wall time the command arrives
        self.s.sendall(text.encode("latin-1") + b"\n")
        return self._drain(wait).decode("latin-1", "replace")

    def resume(self):
        """'x' = leave the monitor, emulation continues."""
        self.s.sendall(b"x\n")
        self.t_resume = time.time()
        self._drain(0.15)

    def batch(self, cmds, wait=0.6):
        """Run monitor commands, then resume.  Returns the answers."""
        out = ""
        for c in cmds:
            out += self._cmd(c, wait)
        self.resume()
        return out

    def screen_text(self):
        # full text screen: 25 rows x 40 bytes = $0400..$07e7
        data = self._cmd("m 0400 07e7", 2.0)
        self.resume()
        raw = []
        for line in data.splitlines():
            # dump lines look like ">C:0400  00 00 ff ... @@..@@" and the
            # first one shares its line with the prompt "(C:$fd83)", so
            # match the bank prefix "C:<addr>" and take the 16 bytes
            # behind it (the ASCII preview comes after them).
            m = re.search(r"C:([0-9a-f]{4})\s+(.*)", line)
            if not m:
                continue
            got = []
            for tok in m.group(2).split():
                if re.fullmatch(r"[0-9a-f]{2}", tok):
                    got.append(int(tok, 16))
                    if len(got) == 16:
                        break
            raw += got
        return decode_screen(bytes(raw))

    def screenshot(self, png):
        base = str(png.with_suffix(""))
        self._cmd('screenshot "%s"' % base, 1.0)
        self.resume()
        bmp = Path(base + ".bmp")
        for _ in range(30):
            if bmp.exists():
                break
            time.sleep(0.1)
        if not bmp.exists():
            raise RuntimeError("VICE screenshot failed for %s" % png)
        if shutil.which("ffmpeg"):
            subprocess.run(["ffmpeg", "-loglevel", "error", "-y",
                            "-i", str(bmp), str(png)], check=False)
        else:
            shutil.copyfile(bmp, png.with_suffix(".bmp"))

    def close(self):
        try:
            if self.s:
                self.s.sendall(b"quit\n")
                self.s.close()
        except OSError:
            pass
        try:
            self.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.proc.kill()
        self.logf.close()


def run_vice(prg, keys, shots, outdir, port):
    v = Vice(prg, port, outdir)
    try:
        v.resume()                      # paused since the connection
        # --- stage detection: wait for the intro text on the screen
        t0_text = None
        last_txt = ""
        deadline = time.time() + 180
        while time.time() < deadline:
            txt = v.screen_text()
            if txt.strip():
                last_txt = txt
            if STAGE_TEXT in txt:
                t0_text = txt
                break
            time.sleep(1.2)
        if t0_text is None:
            v.screenshot(outdir / "vice" / "fail.png")
            raise RuntimeError("VICE: stage %r not reached (screen was %r)"
                               % (STAGE_TEXT, last_txt.strip()[:300]))
        print("vice: t0 reached (%r)" % t0_text.strip()[:60], flush=True)

        # --- checkpoint clock: t0 batch + 4 s rate measurement
        t0_wall = time.time()
        xkey = ensure_xkey()
        for rel, ch in keys:
            if rel == 0.0:
                type_key(xkey, ch)      # machine runs (screen_text resumed)
                print("vice: key at t0 typed", flush=True)
        resp = v.batch(["r"])
        s0 = parse_stopwatch(resp)
        t_resumed = v.t_resume
        time.sleep(4.0)
        resp = v.batch(["r"])
        s1 = parse_stopwatch(resp)
        use_cycles = (s0 is not None and s1 is not None and s1 > s0
                      and v.t_cmd > t_resumed)
        rate = (s1 - s0) / (v.t_cmd - t_resumed) if use_cycles else 985248.0
        print("vice: C64 clock rate %.0f cycles/s%s"
              % (rate, "" if use_cycles else " (nominal, fallback)"), flush=True)
        current = s1

        # --- events
        events = sorted([(rel, "key", ch) for rel, ch in keys]
                        + [(rel, "shot", None) for rel in shots])
        for rel, kind, ch in events:
            if rel == 0.0 and kind == "key":
                continue                      # already queued at t0
            if use_cycles:
                target = s0 + rel * rate
                if current is not None and target > current:
                    time.sleep((target - current) / rate)
            else:
                delay = (t0_wall + rel) - time.time()
                if delay > 0:
                    time.sleep(delay)
            if kind == "key":
                type_key(xkey, ch)      # emulation runs between the batches
                print("vice: t+%.0fs key %r" % (rel, ch), flush=True)
                cmds = ["r"]
            else:
                png = outdir / "vice" / ("t%03d.png" % int(rel))
                cmds = ['screenshot "%s"' % str(png.with_suffix("")),
                        "m d018 d018", "m dd00 dd00",
                        "m d000 d00f", "m d010 d01f", "m d025 d02e",
                        "m d800 dbff", "r"]
                print("vice: t+%.0fs screenshot" % rel, flush=True)
            resp = v.batch(cmds)
            if kind == "shot":
                # the register state at the checkpoint, next to the
                # picture: sprite positions, modes, colors and the
                # color RAM decide how a sprite title is drawn
                (outdir / "vice" /
                 ("t%03d_regs.txt" % int(rel))).write_text(resp)
                # batch() already wrote the .bmp - convert it
                bmp = png.with_suffix(".bmp")
                if bmp.exists() and shutil.which("ffmpeg"):
                    subprocess.run(["ffmpeg", "-loglevel", "error", "-y",
                                    "-i", str(bmp), str(png)], check=False)
                # the registers the screen base is computed from, at the
                # very moment of the screenshot (the monitor paused the
                # emulation, so this is the state the frame shows)
                m18 = re.search(r"C:d018\s+([0-9a-f]{2})", resp)
                m00 = re.search(r"C:dd00\s+([0-9a-f]{2})", resp)
                if m18 and m00:
                    print("vice: t+%.0fs d018=%s dd00=%s"
                          % (rel, m18.group(1), m00.group(1)), flush=True)
            s = parse_stopwatch(resp)
            if s is not None and (current is None or s >= current):
                current = s
        # final state for the report: registers, the 6510 port and the
        # decoder's destination table, the same bytes the QEMU run peeks,
        # plus the screen codes to diff against QEMU's 'c64 screen hex'
        resp = v.batch(["r", "m 0001 0001", "m ac09 ac22", "m 0400 07e7",
                        "m d018 d018", "m dd00 dd00",
                        "m d000 d00f", "m d010 d01f", "m d025 d02e",
                        "m d800 dbff"])
        (outdir / "vice" / "state.txt").write_text(resp)
        print("vice: final", " ".join(resp.split())[:160], flush=True)
        for line in resp.splitlines():
            if re.search(r"C:ac[0-9a-f]{2}\s", line):
                print("vice: tbl %s" % line.strip(), flush=True)
        # the rendered screen lives wherever $D018/$DD00 point, not
        # necessarily at $0400 - dump it at that base, the same bytes
        # QEMU's 'c64 screen hex' reads through vicRead
        d018 = dd00 = None
        for line in resp.splitlines():
            m = re.search(r"C:d018\s+([0-9a-f]{2})", line)
            if m:
                d018 = int(m.group(1), 16)
            m = re.search(r"C:dd00\s+([0-9a-f]{2})", line)
            if m:
                dd00 = int(m.group(1), 16)
        if d018 is not None and dd00 is not None:
            base = ((~dd00 & 3) << 14) | (((d018 >> 4) & 0xf) << 10)
            print("vice: screen base %04x (d018=%02x dd00=%02x)"
                  % (base, d018, dd00), flush=True)
            scr = v.batch(["m %04x %04x" % (base, base + 0x3e7)])
            (outdir / "vice" / "screen.txt").write_text(scr)
        # what the reference actually renders in this final state - the
        # monitor dump above is RAM, the frame may differ (VIC overlays)
        try:
            v.screenshot(outdir / "vice" / "final.png")
            print("vice: final screenshot written", flush=True)
        except Exception as exc:              # noqa: BLE001 - diagnostics
            print("vice: final screenshot failed: %s" % exc, flush=True)
        # full RAM twice, with the emulation running in between: bytes
        # that differ between the two dumps are live IRQ state and get
        # excluded from the diff against QEMU
        for n in (1, 2):
            if n == 2:
                time.sleep(2.0)
            ram = v.batch(["m 0000 ffff"], wait=25.0)
            (outdir / "vice" / ("ram%d.txt" % n)).write_text(ram)
            print("vice: ram dump %d: %d bytes" % (n, len(ram)), flush=True)
    finally:
        v.close()


# ------------------------------------------------------------------- QEMU

def run_qemu(prg, keys, shots, outdir):
    sp, mp = free_port(), free_port()
    proc = subprocess.Popen(
        ["qemu-system-arm", "-M", "raspi1ap", "-m", "512", "-display", "none",
         "-serial", "tcp:127.0.0.1:%d,server=on,wait=off" % sp,
         "-monitor", "tcp:127.0.0.1:%d,server=on,wait=off" % mp,
         "-device", "loader,file=%s,addr=0x100000,force-raw=on"
         % (ROOT / "sdcard" / "ramdisk.bin"),
         "-kernel", str(ROOT / "kernel.elf")],
        stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
    ser = Chan(sp, "serial")
    mon = Chan(mp, "monitor")
    try:
        # --- boot
        for _ in range(10):
            start = len(ser.buf)
            ser.send("ticks\n")
            if ser.wait_for(r"ticks/s:\s+\d+", 4.0, start):
                break
            time.sleep(1.0)
        else:
            raise RuntimeError("QEMU: no shell on the serial port")

        # --- frame rate scales the checkpoint schedule
        mark = len(ser.buf)
        ser.send("c64 fps\n")
        ser.wait_for(r"fps \d+ irq \d+/s", 6.0, mark)
        m = re.findall(r"fps (\d+) irq", ser.text(mark))
        fps = int(m[-1]) if m else 50
        rate = max(fps, 1) / PAL_HZ           # C64 seconds per wall second
        print("qemu: %d fps -> rate %.2f" % (fps, rate), flush=True)

        # --- start the machine (load needs a started c64), then load
        #     the PRG from the shell and RUN in c64 mode
        mark = len(ser.buf)
        ser.send("c64\n")
        if not ser.wait_for(r"kbd: c64", 6.0, mark):
            raise RuntimeError("QEMU: cannot enter c64 mode")
        mark = len(ser.buf)
        ser.send("~~")
        if not ser.wait_for(r"kbd: shell", 6.0, mark):
            raise RuntimeError("QEMU: cannot return to the shell")
        for _ in range(20):
            mark = len(ser.buf)
            ser.send("c64 screen\n")
            if ser.wait_for(r"READY\.", 6.0, mark):
                break
            ser.pump(0.3)
        else:
            raise RuntimeError("QEMU: BASIC never reached READY.")
        mark = len(ser.buf)
        ser.send("load %s\n" % prg.name)
        if not ser.wait_for(r"load: %s" % re.escape(prg.name), 8.0, mark):
            tail = " ".join(ser.text(mark).split())[:120]
            raise RuntimeError("QEMU: load failed (%s)" % tail)
        mark = len(ser.buf)
        ser.send("c64\n")
        if not ser.wait_for(r"kbd: c64", 6.0, mark):
            raise RuntimeError("QEMU: cannot re-enter c64 mode")
        ser.send("RUN\n")

        # --- stage detection (dance: shell -> c64 screen hex -> c64).
        #     The flag keeps the escape toggle in sync on retries.
        t0 = None
        last_txt = ""
        fails = 0
        raw_printed = False
        in_c64 = True               # RUN was sent in c64 mode
        deadline = time.time() + 180
        while time.time() < deadline:
            if in_c64:
                mark = len(ser.buf)
                ser.send("~~")
                if not ser.wait_for(r"kbd: shell", 6.0, mark):
                    fails += 1
                    if fails >= 3:
                        raise RuntimeError("QEMU: no shell after ~~ (serial: %s)"
                                           % serial_tail(ser))
                    time.sleep(1.0)
                    continue        # still in c64 mode, retry the escape
                in_c64 = False
            mark = len(ser.buf)
            ser.send("c64 screen hex\n")
            if not ser.wait_for(r"colors:", 8.0, mark):
                fails += 1
                if fails >= 3:
                    raise RuntimeError("QEMU: no screen dump (serial: %s)"
                                       % serial_tail(ser))
                time.sleep(1.0)
                continue            # still in shell mode, retry the dump
            dump = ser.text(mark)
            if not last_txt and not raw_printed:
                raw_printed = True
                print("qemu: raw dump: %r" % dump[:220], flush=True)
            txt = hex_screen_text(dump)
            if txt.strip():
                last_txt = txt
                print("qemu: screen: %s" % " ".join(txt.split())[:70], flush=True)
            back = len(ser.buf)
            ser.send("c64\n")
            if not ser.wait_for(r"kbd: c64", 6.0, back):
                fails += 1
                if fails >= 3:
                    raise RuntimeError("QEMU: no c64 mode (serial: %s)"
                                       % serial_tail(ser))
                time.sleep(1.0)
                continue            # assume still in shell, retry the dump
            in_c64 = True
            fails = 0
            if STAGE_TEXT in txt:
                t0 = time.time()
                print("qemu: t0 reached", flush=True)
                break
            time.sleep(2.0)
        if t0 is None:
            mon.send("screendump %s/qemu/fail.ppm\n" % outdir)
            time.sleep(1.0)
            ppm_to_png(outdir / "qemu" / "fail.ppm", outdir / "qemu" / "fail.png")
            raise RuntimeError("QEMU: stage %r not reached (screen was %r)"
                               % (STAGE_TEXT, " ".join(last_txt.split())[:300]))

        # --- events on the QEMU clock
        events = sorted([(rel, "key", ch) for rel, ch in keys]
                        + [(rel, "shot", None) for rel in shots])
        for rel, kind, ch in events:
            when = t0 + rel / rate
            delay = when - time.time()
            if delay > 0:
                time.sleep(delay)
            if kind == "key":
                ser.send(ch)
                print("qemu: t+%.0fs key %r" % (rel, ch), flush=True)
            else:
                png = outdir / "qemu" / ("t%03d.png" % int(rel))
                mon.send("screendump %s\n" % str(png.with_suffix(".ppm")))
                time.sleep(1.0)
                ppm_to_png(png.with_suffix(".ppm"), png)
                print("qemu: t+%.0fs screenshot" % rel, flush=True)
                # VIC state at the same checkpoint: the screen base
                # registers live in the shell, not in the QEMU monitor
                mark = len(ser.buf)
                ser.send("~~")
                if ser.wait_for(r"kbd: shell", 6.0, mark):
                    mark = len(ser.buf)
                    ser.send("c64 vic\n")
                    ser.pump(1.5)
                    for line in ser.text(mark).splitlines():
                        if "d018=" in line:
                            print("qemu: t+%.0fs %s"
                                  % (rel, line.strip()), flush=True)
                    back = len(ser.buf)
                    ser.send("c64\n")
                    ser.wait_for(r"kbd: c64", 6.0, back)

        # --- diagnostics: full registers + disassembly at the pc
        mark = len(ser.buf)
        ser.send("~~")
        ser.wait_for(r"kbd: shell", 6.0, mark)
        mark = len(ser.buf)
        ser.send("c64 regs\n")
        ser.pump(1.5)
        regs = ser.text(mark)
        for line in regs.splitlines():
            if line.strip():
                print("qemu: %s" % line.strip(), flush=True)
        m = re.search(r"pc=([0-9a-f]+)", regs)
        if m:
            mark = len(ser.buf)
            ser.send("c64 dis %s\n" % m.group(1))
            ser.pump(2.5)
            for line in ser.text(mark).splitlines():
                if line.strip():
                    print("qemu: dis %s" % line.strip(), flush=True)
        for cmd in ("c64 peek d019", "c64 peek d022"):
            mark = len(ser.buf)
            ser.send(cmd + "\n")
            ser.pump(1.5)
            lines = [l for l in ser.text(mark).splitlines() if l.strip()]
            print("qemu: %s -> %s" % (cmd, lines[-1] if lines else "?"), flush=True)
        # raw RAM (peek = ram.ram(), independent of the PLA): the 6510
        # port and the decoder's destination table at $ac09 - the same
        # bytes the VICE run reports through its monitor
        vals = []
        for addr in [0x0001] + list(range(0xAC09, 0xAC23)):
            mark = len(ser.buf)
            ser.send("c64 peek %04x\n" % addr)
            if not ser.wait_for(r"c64 peek %04x = " % addr, 3.0, mark):
                vals.append("%04x:timeout" % addr)
                continue
            m = re.search(r"= ([0-9a-f]+)", ser.text(mark))
            vals.append("%04x:%s" % (addr, m.group(1) if m else "?"))
        print("qemu: ram " + " ".join(vals), flush=True)
        # effective 6510 port: 'dis' reads through the PLA, 'peek' does
        # not (it returns the raw byte under the port latch)
        for addr in ("0000", "0001"):
            mark = len(ser.buf)
            ser.send("c64 dis %s\n" % addr)
            ser.pump(1.5)
            for line in ser.text(mark).splitlines():
                if line.strip().startswith(addr + ":"):
                    print("qemu: port %s" % line.strip(), flush=True)
        # raw screen codes for the diff against the VICE monitor dump
        mark = len(ser.buf)
        ser.send("c64 screen hex\n")
        ser.pump(2.5)
        screen = ser.text(mark)
        (outdir / "qemu" / "screen.txt").write_text(screen)
        codes = hex_screen_bytes(screen)
        print("qemu: screen codes: %d bytes" % len(codes), flush=True)
        # the registers the screen base is computed from
        for cmd in ("c64 vic", "c64 peek dd00"):
            mark = len(ser.buf)
            ser.send(cmd + "\n")
            ser.pump(1.5)
            for line in ser.text(mark).splitlines():
                if line.strip():
                    print("qemu: %s" % line.strip(), flush=True)
        # sprite state and color RAM at the same checkpoints as the
        # VICE monitor dumps - a sprite title shows whether the mode
        # and color registers are replayed the way the reference does
        # ($D019/$D01E/$D01F stay out: reading them clears flags)
        regs = []
        for addr in ([0xd010, 0xd011, 0xd015, 0xd016, 0xd017, 0xd018,
                      0xd01b, 0xd01c, 0xd01d, 0xd021, 0xd025, 0xd026]
                     + list(range(0xd027, 0xd02f))
                     + list(range(0xd000, 0xd010, 2))):
            mark = len(ser.buf)
            ser.send("c64 peek %04x\n" % addr)
            if not ser.wait_for(r"c64 peek %04x = " % addr, 3.0, mark):
                regs.append("%04x:timeout" % addr)
                continue
            m = re.search(r"= ([0-9a-f]+)", ser.text(mark))
            regs.append("%04x:%s" % (addr, m.group(1) if m else "?"))
        (outdir / "qemu" / "vicregs.txt").write_text("\n".join(regs) + "\n")
        print("qemu: vic regs " + " ".join(regs), flush=True)
        # full RAM twice (raw bytes through ram.ram), the machine keeps
        # running during the dump - bytes that change between the two
        # dumps are live IRQ state and get excluded from the diff
        for n in (1, 2):
            if n == 2:
                time.sleep(2.0)
            t_start = time.time()
            mark = len(ser.buf)
            ser.send("c64 dump 0000 10000\n")
            if not ser.wait_for(r"dump done", 300.0, mark):
                print("qemu: ram dump %d: timeout after %.0fs, tail: %s"
                      % (n, time.time() - t_start, serial_tail(ser)), flush=True)
                continue
            print("qemu: ram dump %d ok in %.1fs" % (n, time.time() - t_start),
                  flush=True)
            (outdir / "qemu" / ("ram%d.txt" % n)).write_text(ser.text(mark))
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()


# ---------------------------------------------------------------- report

def write_index(outdir, prg, keys, shots):
    key_desc = ", ".join("%g:%s" % (r, "space" if c == " " else c)
                         for r, c in sorted(keys))
    lines = [
        "# %s - VICE vs QEMU" % prg.name,
        "",
        "Alignment: t0 = stage %r on the C64 screen." % STAGE_TEXT,
        "Keys: %s" % (key_desc or "-"),
        "",
        "| checkpoint | VICE (reference) | QEMU (this project) |",
        "|---|---|---|",
    ]
    for t in sorted(shots):
        n = "t%03d.png" % int(t)
        lines.append("| t+%03ds | ![](vice/%s) | ![](qemu/%s) |" % (t, n, n))
    lines.append("")
    (outdir / "index.md").write_text("\n".join(lines) + "\n")


def main():
    ap = argparse.ArgumentParser(
        description="run a PRG under VICE and QEMU and pair the screenshots")
    ap.add_argument("prg", help="PRG name (prg/<name>.prg) or path")
    ap.add_argument("--keys", default="0:space",
                    help="comma list of rel-time:key, key 'space' or a char")
    ap.add_argument("--shots", default="0,10,20,30,40,50,60",
                    help="comma list of checkpoint times (s after t0)")
    ap.add_argument("--out", default=None, help="output directory")
    ap.add_argument("--only", choices=("vice", "qemu", "both"), default="both",
                    help="run only one of the two emulators (default: both)")
    args = ap.parse_args()

    prg = Path(args.prg)
    if not prg.exists():
        prg = ROOT / "prg" / (args.prg if args.prg.endswith(".prg")
                              else args.prg + ".prg")
    if not prg.exists():
        ap.error("PRG not found: %s" % args.prg)
    outdir = Path(args.out) if args.out else Path("/tmp/opencode/compare") / prg.stem
    (outdir / "vice").mkdir(parents=True, exist_ok=True)
    (outdir / "qemu").mkdir(parents=True, exist_ok=True)

    keys = parse_keys(args.keys)
    shots = [float(x) for x in args.shots.split(",") if x.strip()]

    if args.only in ("vice", "both"):
        print("== VICE reference: %s" % prg, flush=True)
        run_vice(prg, keys, shots, outdir, free_port())
    if args.only in ("qemu", "both"):
        print("== QEMU: %s" % prg, flush=True)
        run_qemu(prg, keys, shots, outdir)
    write_index(outdir, prg, keys, shots)
    print("report: %s" % (outdir / "index.md"), flush=True)


if __name__ == "__main__":
    main()

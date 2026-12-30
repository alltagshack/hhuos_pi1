#!/usr/bin/env python3
"""End-to-end test of the emulated C64 in QEMU (raspi1ap).

The kernel mirrors every console line to the serial port, so the test
drives the system over one TCP socket (commands, `c64 fps`, `c64
screen`) and uses the QEMU monitor on a second one for screendumps.
The BASIC answers only exist on the C64 screen; `c64 screen` brings
them to the serial port where this script can read them.

Usage:
  python3 tests/e2e_c64.py --report    print the measurements, never fail
  python3 tests/e2e_c64.py --assert    fail on deviations (default)
"""

import argparse
import os
import re
import socket
import struct
import subprocess
import sys
import time
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


class Chan:
    """One TCP connection to QEMU (serial or monitor)."""

    def __init__(self, port, what, timeout=15.0):
        deadline = time.time() + timeout
        while True:
            try:
                self.s = socket.create_connection(("127.0.0.1", port), 2.0)
                break
            except OSError:
                if time.time() > deadline:
                    raise RuntimeError("cannot connect to %s port %d" % (what, port))
                time.sleep(0.1)
        self.s.settimeout(0.2)
        self.buf = b""

    def send(self, text):
        self.s.sendall(text.encode("latin-1"))

    def pump(self, seconds):
        """Read whatever arrives for the given time."""
        end = time.time() + seconds
        while time.time() < end:
            try:
                data = self.s.recv(4096)
            except socket.timeout:
                continue
            if not data:
                break
            self.buf += data

    def wait_for(self, pattern, timeout, start=0):
        """Wait until pattern matches the buffer behind offset start."""
        end = time.time() + timeout
        while time.time() < end:
            if re.search(pattern, self.buf[start:].decode("latin-1")):
                return True
            self.pump(0.2)
        return re.search(pattern, self.buf[start:].decode("latin-1")) is not None

    def quiet(self, seconds=0.5):
        """Wait until the line is silent for the given time."""
        last = len(self.buf)
        idle = 0.0
        while idle < seconds:
            self.pump(0.1)
            if len(self.buf) == last:
                idle += 0.1
            else:
                last = len(self.buf)
                idle = 0.0

    def text(self, start=0):
        return self.buf[start:].decode("latin-1")


def ppm_to_png(src, dst):
    """Minimal PPM (P6) to PNG writer, stdlib only, for inspection."""
    data = src.read_bytes()
    match = re.match(br"P6\s+(\d+)\s+(\d+)\s+\d+\s", data)
    if not match:
        return
    width, height = int(match.group(1)), int(match.group(2))
    pixels = data[match.end():]
    stride = width * 3
    raw = b"".join(b"\x00" + pixels[y * stride:(y + 1) * stride]
                   for y in range(height))

    def chunk(tag, body):
        return (struct.pack(">I", len(body)) + tag + body
                + struct.pack(">I", zlib.crc32(tag + body)))

    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(raw))
           + chunk(b"IEND", b""))
    dst.write_bytes(png)


class Test:
    def __init__(self, assert_mode):
        self.assert_mode = assert_mode
        self.failures = []

    def check(self, ok, text):
        print("e2e: %s %s" % ("ok:  " if ok else "FAIL:", text))
        if not ok:
            self.failures.append(text)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--report", action="store_true",
                        help="print the measurements but do not fail")
    parser.add_argument("--assert", dest="do_assert", action="store_true",
                        help="fail on deviations (default)")
    parser.add_argument("--kernel", default=str(ROOT / "kernel.elf"))
    parser.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-arm"))
    parser.add_argument("--shots", default="/tmp/e2e_c64",
                        help="directory for the screendumps")
    args = parser.parse_args()

    assert_mode = not args.report
    t = Test(assert_mode)
    shots = Path(args.shots)
    shots.mkdir(parents=True, exist_ok=True)

    serial_port = free_port()
    monitor_port = free_port()
    qemu_log = open(shots / "qemu.log", "wb")
    # QEMU starts the kernel directly, there is no firmware that
    # reads config.txt: the loader device takes its role for the
    # ramdisk (ramfsfile/ramfsaddr, 0x100000).
    qemu = subprocess.Popen(
        [args.qemu, "-M", "raspi1ap", "-m", "512", "-display", "none",
         "-serial", "tcp:127.0.0.1:%d,server=on,wait=off" % serial_port,
         "-monitor", "tcp:127.0.0.1:%d,server=on,wait=off" % monitor_port,
         "-device", "loader,file=%s,addr=0x100000,force-raw=on"
         % (ROOT / "sdcard" / "ramdisk.bin"),
         "-kernel", args.kernel],
        stdout=qemu_log, stderr=subprocess.STDOUT)

    ser = mon = None
    try:
        ser = Chan(serial_port, "serial")
        mon = Chan(monitor_port, "monitor")

        def command(line, pattern, timeout=10.0):
            """Send one shell line and wait for its answer."""
            start = len(ser.buf)
            ser.send(line)
            if not ser.wait_for(pattern, timeout, start):
                raise RuntimeError("no answer to %r (wanted %r)\n--- tail ---\n%s"
                                   % (line, pattern, ser.text()[-1500:]))
            return start

        # The shell answers once the scheduler runs; one probe line is
        # short enough for the 16 byte UART fifo while it does not.
        probe = 0
        while True:
            probe += 1
            if probe > 6:
                raise RuntimeError("shell never answered\n--- tail ---\n%s"
                                   % ser.text()[-1500:])
            start = len(ser.buf)
            ser.send("ticks\n")
            if ser.wait_for(r"ticks/s:\s+\d+", 4.0, start):
                break
            time.sleep(1.0)
        ticks = int(re.findall(r"ticks/s:\s+(\d+)", ser.text())[0])
        ser.pump(0.3)  # the switches/s line follows on the serial line
        switches = re.findall(r"switches/s:\s+(\d+)", ser.text())
        print("e2e: shell ready, ticks/s: %d switches/s: %s"
              % (ticks, switches[-1] if switches else "?"))
        # 99 or 100: the one second window can catch one tick less
        t.check(99 <= ticks <= 101, "system time runs at 10 ms (ticks/s: 100)")

        # Start the machine and wait for BASIC.
        start = time.time()
        command("c64\n", r"kbd: c64")
        command("~~", r"kbd: shell")
        ready = False
        while time.time() - start < 60.0:
            mark = len(ser.buf)
            ser.send("c64 screen\n")
            if ser.wait_for(r"READY\.", 6.0, mark):
                ready = True
                break
            ser.quiet(0.3)
        t.check(ready, "BASIC reaches READY. (after %.1f s)" % (time.time() - start))
        if not ready:
            raise RuntimeError("no READY. on the C64 screen")

        # Timing of the machine. READY. appears in the middle of a
        # screen dump; wait until the dump and its per-line yields are
        # gone, otherwise they inflate the frame rate of the window.
        ser.quiet(1.2)
        time.sleep(1.0)
        command("c64 fps\n", r"late avg\s+\d+")
        fps_line = re.findall(r"fps (\d+) irq (\d+)/s", ser.text())
        work_line = re.findall(r"work avg (\d+)us max (\d+)us overruns (\d+)"
                               r" preempted (\d+)", ser.text())
        late_line = re.findall(r"late avg (\d+)us max (\d+)us", ser.text())
        extra_line = re.findall(r"switches (\d+) calls (\d+)", ser.text())
        fps = int(fps_line[-1][0]) if fps_line else -1
        irq = int(fps_line[-1][1]) if fps_line else -1
        overruns = int(work_line[-1][2]) if work_line else -1
        preempted = int(work_line[-1][3]) if work_line else -1
        late = int(late_line[-1][0]) if late_line else -1
        switches = extra_line[-1][0] if extra_line else "?"
        calls = extra_line[-1][1] if extra_line else "?"
        print("e2e: fps %d irq %d/s work %s overruns %s preempted %s late %sus"
              " switches %s calls %s"
              % (fps, irq, work_line[-1][:2] if work_line else "?",
                 overruns, preempted, late, switches, calls))
        t.check(fps >= 45, "frame rate >= 45 fps (got %d)" % fps)
        t.check(55 <= irq <= 65, "IRQ rate 55-65/s (got %d)" % irq)
        t.check(overruns == 0, "no frame overruns (got %d)" % overruns)

        # The cursor of the BASIC editor blinks in the screen RAM; four
        # shots over more than half a second must not all be identical.
        blink = []
        for i in range(4):
            path = shots / ("blink%d.ppm" % i)
            mon.send("screendump %s\n" % path)
            deadline = time.time() + 3.0
            while not path.exists() and time.time() < deadline:
                mon.pump(0.1)
            if path.exists():
                blink.append(path.read_bytes())
                ppm_to_png(path, shots / ("blink%d.png" % i))
            time.sleep(0.15)
        same = len(blink) >= 2 and all(b == blink[0] for b in blink)
        t.check(len(blink) >= 2 and not same,
                "cursor blinks (%d screendumps differ)" % len(blink))

        # Typing: the line and the answer must be complete after a second.
        def type_and_read(line, wait, need_line, need_answer):
            command("c64\n", r"kbd: c64")
            ser.send(line + "\n")
            time.sleep(wait)
            command("~~", r"kbd: shell")
            mark = len(ser.buf)
            ser.send("c64 screen\n")
            ser.quiet(1.0)
            screen = ser.text(mark)
            lines = [l.strip() for l in screen.splitlines()]
            ok_line = any(need_line in l for l in lines)
            ok_answer = need_answer in lines
            t.check(ok_line, "%r complete after %.1fs" % (line, wait))
            t.check(ok_answer, "answer %r on the screen" % need_answer)
            if not (ok_line and ok_answer):
                print("e2e: screen was:\n%s" % screen)

        type_and_read("PRINT 88+11", 1.0, "PRINT 88+11", "99")
        type_and_read('?\"HI\"', 1.0, '?\"HI\"', "HI")

        # Keys the serial line cannot carry as one byte: a cursor
        # sequence and F1 go into the matrix without an echo, the
        # sticky CTRL announces itself on the serial line.
        start = command("c64\n", r"kbd: c64")
        if not ser.wait_for(r"ctrl\+O = SHIFT", 3.0, start):
            raise RuntimeError("no sticky key hint after 'c64'\n"
                               "--- tail ---\n%s" % ser.text()[-1500:])
        t.check(True, "the 'c64' hint lists the sticky keys")
        ser.send("\x1b[B")      # cursor down -> the matrix
        ser.send("\x1b[11~")    # F1 -> the matrix
        ser.send("\x00")        # Ctrl+Space: hold CTRL in the machine
        if not ser.wait_for(r"ctrl: on", 5.0, start):
            raise RuntimeError("sticky CTRL did not toggle\n--- tail ---\n%s"
                               % ser.text()[-1500:])
        start = len(ser.buf)
        ser.send("\x00")        # and release it again
        if not ser.wait_for(r"ctrl: off", 5.0, start):
            raise RuntimeError("sticky CTRL did not toggle back\n"
                               "--- tail ---\n%s" % ser.text()[-1500:])
        # Sticky SHIFT: Ctrl+O holds it, SHIFT+1 types '!' - without
        # the modifier the same key would put a '1' on the screen.
        start = len(ser.buf)
        ser.send("\x0f")
        if not ser.wait_for(r"shift: on", 5.0, start):
            raise RuntimeError("sticky SHIFT did not toggle\n--- tail ---\n%s"
                               % ser.text()[-1500:])
        ser.send("1")
        time.sleep(0.3)         # the key needs two frames in the matrix
        start = len(ser.buf)
        ser.send("\x0f")
        if not ser.wait_for(r"shift: off", 5.0, start):
            raise RuntimeError("sticky SHIFT did not toggle back\n"
                               "--- tail ---\n%s" % ser.text()[-1500:])

        # SHIFT+C= is the character set switch of the real machine.
        # The '!' of the test above still sits on the input line, so
        # execute it first. Then the query goes in without a newline,
        # both stickies complete the combination - the shell prints
        # 'shift+c=: charset' and the frame loop drops both keys again
        # - and the executed PEEKs prove it: PEEK(53272) is $D018
        # (bit 1 selects the set: 20 = 0x14 normal, 22 = 0x16), and
        # PEEK(653) is $028D, the modifier state of the matrix, which
        # has to be 0 again after the release.
        ser.send("\n")
        time.sleep(0.5)
        ser.send("?PEEK(53272)\n")
        time.sleep(1.5)         # ~55 ms per key, 15 keys
        ser.send("?PEEK(53272),PEEK(653)")
        time.sleep(2.0)         # 22 keys stay on the input line
        start = len(ser.buf)
        ser.send("\x0f")
        if not ser.wait_for(r"shift: on", 5.0, start):
            raise RuntimeError("sticky SHIFT did not toggle\n"
                               "--- tail ---\n%s" % ser.text()[-1500:])
        start = len(ser.buf)
        ser.send("\x0c")
        if not ser.wait_for(r"shift\+c=: charset", 5.0, start):
            raise RuntimeError("SHIFT+C= did not announce the switch\n"
                               "--- tail ---\n%s" % ser.text()[-1500:])
        time.sleep(0.6)         # the combination holds both, then drops
        ser.send("\n")          # execute the pending query
        time.sleep(2.0)
        t.check(True, "SHIFT+C= announces the character set switch")

        t.check(True, "escape sequences and sticky CTRL/SHIFT work")
        command("~~", r"kbd: shell")
        mark = len(ser.buf)
        ser.send("c64 screen\n")
        ser.quiet(1.0)
        screen = ser.text(mark)
        t.check("!" in screen, "SHIFT+1 typed '!' on the screen")
        if "!" not in screen:
            print("e2e: screen was:\n%s" % screen)
        rows = [l.strip() for l in screen.splitlines()]
        t.check("20" in rows, "PEEK(53272) reads 20 before SHIFT+C=")
        t.check(any(r.split() == ["22", "0"] for r in rows),
                "after SHIFT+C=: $D018=22 (set switched) and $028D=0 "
                "(both stickies dropped again)")
        if not any(r.split() == ["22", "0"] for r in rows):
            print("e2e: screen was:\n%s" % screen)

        # The ramdisk: list the files, load one into the machine and
        # read its first bytes back from the memory. prg/ is not part
        # of the repository, so the file checks only run when the
        # directory has images.
        command("ramdisk\n", r"\d+ files")
        t.check(True, "the ramdisk lists its files")
        # An image at another address: nothing is loaded there (the
        # loader puts it at 0x100000), so the shell must report the
        # missing header right away instead of reading garbage.
        command("ramdisk 524288\n", r"no image at 0x80000 \(bad magic\)")
        t.check(True, "ramdisk <addr> reports a missing image")
        # Point back at the loaded image, the load tests need it.
        command("ramdisk 1048576\n", r"ramdisk: image at 0x100000")
        t.check(True, "ramdisk <addr> selects the loaded image")
        prg_path = ROOT / "prg" / "arkanoid.prg"
        if prg_path.exists():
            prg = prg_path.read_bytes()
            addr = prg[0] | (prg[1] << 8)
            command("load nosuch.prg\n", r"no such file")
            t.check(True, "load reports a missing file")
            command("load arkanoid.prg\n",
                    r"load: arkanoid\.prg -> \$%04x" % addr)
            t.check(True, "load copies arkanoid.prg into the machine")
            # The first payload bytes have to be at the load address.
            command("c64\n", r"kbd: c64")
            ser.send("?PEEK(%d),PEEK(%d)\n" % (addr, addr + 1))
            time.sleep(2.5)     # 21 keys at ~55 ms each
            command("~~", r"kbd: shell")
            mark = len(ser.buf)
            ser.send("c64 screen\n")
            ser.quiet(1.0)
            pairs = []
            for row in ser.text(mark).splitlines():
                parts = row.split()
                if len(parts) == 2 and all(p.isdigit() for p in parts):
                    pairs.append(parts)
            want = [str(prg[2]), str(prg[3])]
            t.check(want in pairs,
                    "the loaded bytes %s are at $%04x in the machine"
                    % (" ".join(want), addr))
            if want not in pairs:
                print("e2e: screen was:\n%s" % ser.text(mark))

        # The shell takes the display back.
        command("c64 off\n", r"c64 off")
        command("rev\n", r"Pi revision code", 10.0)
        t.check(True, "shell works again after 'c64 off'")

        # The two control ports can be exchanged for the short pin
        # header that only reaches the pins of port 1.
        command("joy swap\n", r"joystick ports: swapped")
        command("joy\n", r", ports swapped")
        command("joy swap\n", r"joystick ports: normal")
        t.check(True, "joy swap exchanges the joystick ports")

    except Exception as exc:  # noqa: BLE001 - report and clean up
        t.check(False, "infrastructure: %s" % exc)
    finally:
        try:
            if mon is not None:
                mon.send("quit\n")
                mon.pump(0.5)
        except Exception:
            pass
        try:
            qemu.terminate()
            qemu.wait(timeout=5)
        except Exception:
            qemu.kill()
        qemu_log.close()

    if t.failures:
        print("e2e: %d failure(s): %s" % (len(t.failures), "; ".join(t.failures)))
        return 1 if assert_mode else 0
    print("e2e: PASS" + ("" if assert_mode else " (report mode)"))
    return 0


if __name__ == "__main__":
    sys.exit(main())

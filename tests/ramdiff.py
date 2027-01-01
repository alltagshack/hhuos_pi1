#!/usr/bin/env python3
"""Diff two full 64K RAM dumps of the same C64 run (VICE vs QEMU).

Usage: ramdiff.py <vice.txt> <qemu.txt> [vice_ram2.txt]

The VICE side is a monitor "m 0000 ffff" dump (read through the memory
map), the QEMU side a "c64 dump 0000 10000" shell dump (raw bytes from
ram.ram()).  Two ranges are therefore not comparable and are excluded:

  $0000-$0001   VICE shows the 6510 port registers, the raw dump shows
                the RAM underneath (the port writes are intercepted).
  $d000-$dfff   VICE shows the live VIC/SID/CIA registers and the color
                RAM through the I/O map (reads like $d019 even have side
                effects), the raw dump shows the RAM underneath.

If a second VICE dump is given, bytes that differ between the two VICE
dumps are live state (raster position, SID readback, ...) and are also
excluded - without a second QEMU dump, QEMU-only volatile bytes (music
player state driven by IRQ timing) can still show up as differences.
"""

import pathlib
import re
import sys


def parse_vice(path):
    """Monitor dump: '>C:eeee  xx xx xx xx  ...' - 16 bytes per line."""
    mem = bytearray(65536)
    n = 0
    for line in pathlib.Path(path).read_text().splitlines():
        m = re.search(r">C:([0-9a-f]{4})\s\s(.{50})", line)
        if not m:
            continue
        base = int(m.group(1), 16)
        bs = [int(x, 16) for x in m.group(2).split()]
        if len(bs) != 16:
            raise ValueError("bad line: %r" % line)
        mem[base:base + 16] = bytes(bs)
        n += 1
    if n != 4096:
        raise ValueError("%s: %d lines, expected 4096" % (path, n))
    return bytes(mem)


def parse_qemu(path):
    """Shell dump: 'dump eeee: xx xx ...' - 16 bytes per line."""
    mem = bytearray(65536)
    n = 0
    for line in pathlib.Path(path).read_text().splitlines():
        m = re.match(r"^dump ([0-9a-f]{1,4}): (.+)$", line)
        if not m:
            continue
        base = int(m.group(1), 16)
        bs = [int(x, 16) for x in m.group(2).split()]
        mem[base:base + len(bs)] = bytes(bs)
        n += 1
    if n != 4096:
        raise ValueError("%s: %d lines, expected 4096" % (path, n))
    return bytes(mem)


def regions(addrs):
    out = []
    for a in addrs:
        if out and a == out[-1][1] + 1:
            out[-1][1] = a
        else:
            out.append([a, a])
    return out


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    vice = parse_vice(argv[1])
    qemu = parse_qemu(argv[2])
    volatile = set()
    if len(argv) > 3:
        v2 = parse_vice(argv[3])
        volatile = {i for i in range(65536) if vice[i] != v2[i]}
        print("vice ram1 vs ram2: %d volatile bytes (excluded)" % len(volatile))

    excluded = set(range(0x0000, 0x0002)) | set(range(0xd000, 0xe000))

    diff = [i for i in range(65536)
            if vice[i] != qemu[i] and i not in volatile and i not in excluded]
    print("stable diffs vice vs qemu: %d bytes" % len(diff))
    regs = regions(diff)
    print("%d regions:" % len(regs))
    for a, b in regs:
        if a == b:
            print("  $%04x: vice=%02x qemu=%02x" % (a, vice[a], qemu[a]))
        else:
            show = min(b + 1, a + 16)
            print("  $%04x-$%04x (%d): vice=%s | qemu=%s" %
                  (a, b, b - a + 1,
                   " ".join("%02x" % vice[i] for i in range(a, show)),
                   " ".join("%02x" % qemu[i] for i in range(a, show))))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

#!/usr/bin/env python3
"""Build the ramdisk image from the PRG files of a directory.

The image is linked into the kernel (like the C64 ROMs) so the files
are there without a second file on the SD card. Layout, all numbers
little endian:

    0   magic   "RAMD"
    4   u32     count           number of files
    8   u32     total           size of the whole image in bytes
    12  count records, 40 bytes each:
        char    name[32]        NUL terminated file name
        u32     size            file size in bytes
        u32     offset          absolute offset in the image
    ... the files themselves, a .prg starts with its load address

The recipe in the Makefile runs on every build because make cannot
depend on the file names one by one (they contain spaces). The image
is therefore only rewritten when the content changed, so the link
stays untouched when nothing moved.

Usage:
  tools/mkramdisk.py <prg-dir> <out>
"""

import os
import struct
import sys

MAGIC = b"RAMD"
HEAD = 12            # magic + count + total
REC = 40             # one record: name[32] + size + offset
NAME = 32


def build(src):
    """Return the image of all *.prg files in src, sorted by name."""
    names = sorted(n for n in os.listdir(src)
                   if n.lower().endswith(".prg"))
    records = []
    blobs = []
    pos = HEAD + REC * len(names)
    for name in names:
        if len(name) >= NAME:
            print("mkramdisk: warning: %r is too long, skipped" % name,
                  file=sys.stderr)
            continue
        with open(os.path.join(src, name), "rb") as handle:
            data = handle.read()
        if len(data) < 3:       # two address bytes plus something
            print("mkramdisk: warning: %r is too short, skipped" % name,
                  file=sys.stderr)
            continue
        records.append((name, len(data), pos))
        blobs.append(data)
        pos += len(data)

    out = bytearray()
    out += MAGIC
    out += struct.pack("<II", len(records), pos)
    for name, size, offset in records:
        out += name.encode("latin-1").ljust(NAME, b"\0")
        out += struct.pack("<II", size, offset)
    out += b"".join(blobs)
    return bytes(out)


def main(argv):
    if len(argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    src, dst = argv[1], argv[2]
    data = build(src)
    # Content stable: an unchanged image keeps its modification time
    # and the linker does not run again.
    if os.path.exists(dst) and open(dst, "rb").read() == data:
        return 0
    with open(dst, "wb") as handle:
        handle.write(data)
    count = struct.unpack_from("<I", data, 4)[0]
    print("mkramdisk: %s: %d files, %d bytes" % (dst, count, len(data)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

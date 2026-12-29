#pragma once

/*
 * The C64 character generator as a font for the C64 Pi1 OS console.
 *
 * The glyphs are taken from the linked-in chargen image at run time
 * (roms/chargen.bin, see roms/README.md: the ROM is copyrighted and
 * only ever exists in the build artifacts). The 2048 byte table is
 * indexed by ASCII, mapped onto the two character sets of the ROM:
 *
 *   0x20-0x3F  punctuation and digits, identical in both sets
 *   0x40-0x5F  set 1: '@', 'A'-'Z', '[', '\', ']', '^', '_'
 *   0x60-0x7F  set 2: '`', 'a'-'z', '{', '|', '}', '~'
 *
 * Lower case letters therefore keep their shape - the console text
 * stays readable, only the glyph style is the C64's. The control
 * area 0x00-0x1F is blank and 0x80-0xFF holds the reverse images,
 * like the codes 128-255 on a real C64.
 */

/// Build (once) and return the 256 x 8 byte font table.
unsigned char* fontC64();

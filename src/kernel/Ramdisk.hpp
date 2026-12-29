#pragma once

#include <stdint.h>

/*
 * The ramdisk with the PRG files of prg/: tools/mkramdisk.py packs
 * them into sdcard/ramdisk.bin, the firmware loads it to 0x100000
 * (config.txt, ramfsaddr) and the shell lists and loads it with
 * 'ramdisk' and 'load <file>'. An image at another address is
 * selected with 'ramdisk <addr>', the format is described in
 * tools/mkramdisk.py.
 */
namespace Ramdisk {

/**
 * The image at OS::ramdiskAddr with its checked header. Returns
 * nullptr when there is no address or the header does not hold
 * (bad magic, bad sizes).
 */
const uint8_t* image(uint32_t* size);

/// Number of files in the image, 0 when there is none.
unsigned count();

/**
 * File i: name, load address (the first two bytes of the file, little
 * endian) and size in bytes. Returns false when i is out of range.
 */
bool entry(unsigned i, const char** name, unsigned* loadAddr,
    uint32_t* size);

/**
 * The bytes of a file including the two load address bytes, the name
 * is matched without regard to case. Returns nullptr when the image
 * has no such file.
 */
const uint8_t* file(const char* name, uint32_t* size);

} // namespace Ramdisk

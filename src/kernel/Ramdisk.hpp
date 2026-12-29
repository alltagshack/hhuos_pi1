#pragma once

#include <stdint.h>

/*
 * The ramdisk with the PRG files of prg/: tools/mkramdisk.py packs
 * them into one image, the build links it into the kernel (like the
 * C64 ROMs) and the shell lists and loads it with 'ramdisk' and
 * 'load <file>'. An image the bootloader placed in memory instead is
 * selected with 'ramdisk <addr>', both have the same format (see
 * tools/mkramdisk.py).
 */
namespace Ramdisk {

/**
 * The image in use: the external one at OS::ramdiskAddr when the
 * shell has set an address, otherwise the one linked into the kernel.
 * Returns nullptr when there is none (no address, bad magic or a
 * size that does not match the linked image).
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

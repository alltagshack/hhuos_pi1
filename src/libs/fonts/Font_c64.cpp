#include "libs/fonts/Font_c64.hpp"

/*
 * The character generator image, wrapped into a data object by the
 * Makefile (objcopy -I binary roms/chargen.bin). Same symbol as in
 * c64/Memory.cpp, which serves the image to the emulated VIC.
 */
extern unsigned char _binary_roms_chargen_bin_start[];

namespace {

unsigned char table[256 * 8];
bool ready = false;

} // namespace

unsigned char* fontC64()
{
    if (!ready) {
        const unsigned char* rom = _binary_roms_chargen_bin_start;

        for (int c = 0; c < 256; ++c) {
            int src;
            if (c < 0x20) {
                src = -1;               /* control characters: blank */
            } else if (c < 0x40) {
                src = c;                /* space .. ?, ASCII identical */
            } else if (c < 0x60) {
                src = c - 0x40;         /* set 1: @ A-Z [\]^_ */
            } else {
                /* Set 2 starts at byte 0x800 = character index 0x100. */
                src = 0x100 + (c - 0x60); /* set 2: ` a-z {|}~ */
            }

            for (int r = 0; r < 8; ++r) {
                table[c * 8 + r] = (src < 0) ? 0 : rom[src * 8 + r];
            }
        }

        /* Codes 128-255 are the reverse images, like on the C64. */
        for (int c = 0; c < 128; ++c) {
            for (int r = 0; r < 8; ++r) {
                table[(c + 128) * 8 + r] = ~table[c * 8 + r];
            }
        }

        ready = true;
    }

    return table;
}

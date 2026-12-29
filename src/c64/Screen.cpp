#include "c64/Screen.hpp"

#include "c64/Memory.hpp"
#include "c64/Vic.hpp"
#include "devices/VESA.hpp"
#include "libs/Graphics.hpp"

namespace {

/*
 * The usual C64 colors (Pepto). RGB_24 matches the BGR pixel order of
 * the framebuffer, so the value can be stored as it is.
 */
const uint32_t PALETTE[16] = {
    RGB_24(0x00, 0x00, 0x00), /* 0 black        */
    RGB_24(0xff, 0xff, 0xff), /* 1 white        */
    RGB_24(0x68, 0x37, 0x2b), /* 2 red          */
    RGB_24(0x70, 0xa4, 0xb2), /* 3 cyan         */
    RGB_24(0x6f, 0x3d, 0x86), /* 4 purple       */
    RGB_24(0x58, 0x8d, 0x43), /* 5 green        */
    RGB_24(0x35, 0x28, 0x79), /* 6 blue         */
    RGB_24(0xb8, 0xc7, 0x6f), /* 7 yellow       */
    RGB_24(0x6f, 0x4f, 0x25), /* 8 orange       */
    RGB_24(0x43, 0x39, 0x00), /* 9 brown        */
    RGB_24(0x9a, 0x67, 0x59), /* 10 light red   */
    RGB_24(0x44, 0x44, 0x44), /* 11 dark gray   */
    RGB_24(0x6c, 0x6c, 0x6c), /* 12 gray        */
    RGB_24(0x9a, 0xd2, 0x84), /* 13 light green */
    RGB_24(0x6c, 0x5e, 0xb5), /* 14 light blue  */
    RGB_24(0x95, 0x95, 0x95)  /* 15 light gray  */
};

} // namespace

Screen::Screen()
    : _oldBorder(0), _oldBackground(0), _oldScreenBase(0),
      _oldCharBase(0), _valid(false)
{
    for (unsigned i = 0; i < sizeof(_oldChar); ++i) {
        _oldChar[i] = 0;
        _oldColor[i] = 0;
    }
}

void Screen::fill(uint32_t* fb, int xs, int ys, uint32_t col)
{
    const int count = xs * ys;
    for (int i = 0; i < count; ++i) {
        fb[i] = col;
    }
}

void Screen::cell(Memory& mem, uint32_t* fb, int xs, uint16_t charBase,
    int col, int row, uint8_t ch, uint8_t fg, uint8_t bg)
{
    const uint32_t fgCol = PALETTE[fg & 0x0f];
    const uint32_t bgCol = PALETTE[bg & 0x0f];
    const int x0 = col * 8 * SCALE;
    const int y0 = row * 8 * SCALE;

    for (int r = 0; r < 8; ++r) {
        /*
         * The character ROM already holds the reverse images for the
         * codes 128-255, so both halves work the same way here.
         */
        const uint8_t bits = mem.vicRead(
            static_cast<uint16_t>(charBase + ch * 8 + r));
        for (int c = 0; c < 8; ++c) {
            const uint32_t col2 = (bits & (0x80 >> c)) ? fgCol : bgCol;
            for (int sy = 0; sy < SCALE; ++sy) {
                uint32_t* line = fb + (y0 + r * SCALE + sy) * xs + x0;
                for (int sx = 0; sx < SCALE; ++sx) {
                    line[c * SCALE + sx] = col2;
                }
            }
        }
    }
}

void Screen::render(Memory& mem, Vic& vic, uint8_t cia2PortA)
{
    uint32_t* const fb = reinterpret_cast<uint32_t*>(VESA::me()._lfb);
    const int xs = VESA::me()._xres;
    const int ys = VESA::me()._yres;
    if (fb == nullptr || xs < WIDTH || ys < HEIGHT) {
        return;
    }

    const uint8_t border = vic.border();
    const uint8_t background = vic.background();
    const bool all = !_valid || border != _oldBorder
                             || background != _oldBackground;

    /* The C64 picture is centered, everything else is border color. */
    const int left = (xs - WIDTH) / 2;
    const int top = (ys - HEIGHT) / 2;

    if (all) {
        const uint32_t col = PALETTE[border];
        for (int y = 0; y < ys; ++y) {
            fill(fb + y * xs, xs, 1, col);
        }
    }

    /*
     * $D018 holds the screen at bits 4-7 and the character set at bits
     * 1-3, both relative to the 16 KiB bank CIA2 port A selects.
     */
    const uint8_t bank = static_cast<uint8_t>(~cia2PortA & 0x03);
    const uint8_t video = vic.reg(0x18);
    const uint16_t screenBase = static_cast<uint16_t>(
        (bank << 14) | (((video >> 4) & 0x0f) << 10));
    const uint16_t charBase = static_cast<uint16_t>(
        (bank << 14) | (((video >> 1) & 0x07) << 11));

    /*
     * The bases belong into the cell comparison: a switched character
     * set (SHIFT+C=) or another bank changes every glyph without a
     * single screen code changing - without this the cells would be
     * kept and the switch stays invisible on the screen.
     */
    const bool base = screenBase != _oldScreenBase
                   || charBase != _oldCharBase;

    uint32_t* const picture = fb + top * xs + left;

    for (int row = 0; row < ROWS; ++row) {
        for (int col = 0; col < COLS; ++col) {
            const int i = row * COLS + col;
            const uint8_t ch = mem.vicRead(
                static_cast<uint16_t>(screenBase + i));
            const uint8_t fg = static_cast<uint8_t>(mem.color(i) & 0x0f);
            if (!all && !base && ch == _oldChar[i] && fg == _oldColor[i]) {
                continue;
            }
            cell(mem, picture, xs, charBase, col, row, ch, fg, background);
            _oldChar[i] = ch;
            _oldColor[i] = fg;
        }
    }

    _oldBorder = border;
    _oldBackground = background;
    _oldScreenBase = screenBase;
    _oldCharBase = charBase;
    _valid = true;
}

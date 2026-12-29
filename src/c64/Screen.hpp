#pragma once

#include <stdint.h>

class Memory;
class Vic;

/*
 * Builds the picture the VIC delivers and writes it into the Pi
 * framebuffer: the 40x25 text mode, scaled by two so that the 320x200
 * C64 screen fills 640x400 of the 800x600 display, centered with the
 * border color on all four sides - the offsets are exactly those of
 * the real visible area (384x272 at scale two). Only the cells that
 * changed since the last call are drawn, so a quiet screen costs
 * almost nothing.
 *
 * Bitmap mode, sprites and the multi color text (M4) are not there.
 */
class Screen {
public:
    Screen();

    void render(Memory& mem, Vic& vic, uint8_t cia2PortA);

    static const int COLS = 40; ///< text screen cells per row
    static const int ROWS = 25; ///< text screen rows

private:
    static const int SCALE = 2;
    static const int WIDTH = COLS * 8 * SCALE;  ///< 640
    static const int HEIGHT = ROWS * 8 * SCALE; ///< 400

    void fill(uint32_t* fb, int xs, int ys, uint32_t col);
    void cell(Memory& mem, uint32_t* fb, int xs, uint16_t charBase,
        int col, int row, uint8_t ch, uint8_t fg, uint8_t bg);

    uint8_t _oldChar[COLS * ROWS];
    uint8_t _oldColor[COLS * ROWS];
    uint8_t _oldBorder;
    uint8_t _oldBackground;
    uint16_t _oldScreenBase; ///< screen base of the last call
    uint16_t _oldCharBase;   ///< character set base of the last call
    bool _valid;
};

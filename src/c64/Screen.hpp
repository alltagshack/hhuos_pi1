#pragma once

#include <stdint.h>

class Memory;
class Vic;

/*
 * Builds the picture the VIC delivers and writes it into the Pi
 * framebuffer: the 40x25 screen in the four VIC modes (text and
 * bitmap, each hires or multicolor), scaled by two so that the
 * 320x200 C64 screen fills 640x400 of the 800x600 display, centered
 * with the border color on all four sides - the offsets are exactly
 * those of the real visible area (384x272 at scale two). Only the
 * cells that changed since the last call are drawn, so a quiet screen
 * costs almost nothing: a cell compares its screen code, its color
 * RAM and the eight source bytes (character set or bitmap), a mode or
 * base switch redraws everything. Sprites are not there (M4).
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
    void cell(uint32_t* fb, int xs, int col, int row, int mode,
        uint8_t ch, uint8_t fg, uint8_t bg, const uint8_t bits[8]);

    uint8_t _oldChar[COLS * ROWS];
    uint8_t _oldColor[COLS * ROWS];
    uint64_t _oldBits[COLS * ROWS]; ///< source bytes of the last draw
    uint8_t _oldBorder;
    uint8_t _oldBackground;
    uint8_t _oldMode;      ///< VIC mode bits of the last call
    uint8_t _oldEcm[3];    ///< background registers while ECM is on
    uint16_t _oldScreenBase; ///< screen base of the last call
    uint16_t _oldCharBase;   ///< character set/bitmap base of the last call
    bool _valid;
};

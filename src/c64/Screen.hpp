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
 * RAM, the eight source bytes (character set or bitmap) and the
 * background of its own row, a mode or base switch redraws
 * everything. Raster splits and sprite reloads replay in raster
 * order: one background color and fine scroll per line, and every
 * time a sprite's Y position comes up it starts again with the
 * position, size and data pointer of that moment - that is how games
 * show more than eight sprites. On top of the cells the sprites go,
 * sprite 0 highest, with their expansion, multicolor, priority
 * against the picture and the collisions in $D01E/$D01F.
 */
class Screen {
public:
    Screen();

    void render(Memory& mem, Vic& vic, uint8_t cia2PortA);

    /// Background color of the sample lines 51, 187, 200 and 250.
    const uint8_t* debugBg() const { return _dbgBg; }

    static const int COLS = 40; ///< text screen cells per row
    static const int ROWS = 25; ///< text screen rows

private:
    static const int SCALE = 2;
    static const int WIDTH = COLS * 8 * SCALE;  ///< 640
    static const int HEIGHT = ROWS * 8 * SCALE; ///< 400

    void fill(uint32_t* fb, int xs, int ys, uint32_t col);
    void cell(uint32_t* fb, int xs, int col, int row, int mode,
        uint8_t ch, uint8_t fg, uint8_t bg, const uint8_t* bgLine,
        const uint8_t* scroll, uint8_t bg1, uint8_t bg2,
        const uint8_t bits[8]);

    uint8_t _oldChar[COLS * ROWS];
    uint8_t _oldColor[COLS * ROWS];
    uint64_t _oldBits[COLS * ROWS]; ///< source bytes of the last draw
    uint8_t _oldBorder;
    uint8_t _oldBg[2];     ///< $D022/$D023 of the last call
    uint8_t _oldBgRow[ROWS]; ///< background lines of every row
    uint8_t _oldRowShift[ROWS]; ///< scroll of every row of the last draw
    uint8_t _oldRowMode[ROWS];   ///< hires/multicolor text/bitmap per row
    uint8_t _oldEcm[3];    ///< background registers while ECM is on
    uint8_t _oldCsel;      ///< 38/40 column state of the last call
    uint16_t _oldRowScreenBase[ROWS]; ///< screen matrix base per row
    uint16_t _oldRowSrcBase[ROWS];    ///< character/bitmap base per row
    uint16_t _oldSprBox[8][4]; ///< sprite rectangles of the last draw
    bool _valid;
    uint8_t _dbgBg[4];       ///< sample lines of the last draw
};

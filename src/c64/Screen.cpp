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

/* The four VIC modes: text and bitmap, each hires or multicolor. */
enum {
    MODE_TX_HIRES,  ///< 1 bit per pixel, fg from the color RAM
    MODE_TX_MULTI,  ///< 2 bits per pixel, per character selection
    MODE_BM_HIRES,  ///< 1 bit per pixel from the bitmap
    MODE_BM_MULTI   ///< 2 bits per pixel from the bitmap
};

/*
 * The first raster line of the 25 text rows on a PAL machine, and the
 * number of lines the picture covers. Every output line maps to one
 * of these raster lines, which is where the split colors come from.
 */
const int SCREEN_TOP = 51;
const int SCREEN_LINES = 200;
const int VIC_LINES = 312;
const uint8_t NO_ECM = 0xff; ///< no extended background color mode

} // namespace

Screen::Screen()
    : _oldBorder(0), _oldBackground(0), _oldSplitHash(0), _oldMode(0xff),
      _oldScreenBase(0), _oldCharBase(0), _oldCsel(0xff), _valid(false)
{
    for (unsigned i = 0; i < sizeof(_oldChar); ++i) {
        _oldChar[i] = 0;
        _oldColor[i] = 0;
        _oldBits[i] = 0;
    }
    for (unsigned i = 0; i < sizeof(_oldEcm); ++i) {
        _oldEcm[i] = 0;
    }
    for (unsigned i = 0; i < sizeof(_oldBg); ++i) {
        _oldBg[i] = 0;
    }
    for (unsigned i = 0; i < sizeof(_oldRowShift); ++i) {
        _oldRowShift[i] = 0;
    }
    for (unsigned s = 0; s < 8; ++s) {
        for (unsigned k = 0; k < 4; ++k) {
            _oldSprBox[s][k] = 0;
        }
    }
    for (unsigned i = 0; i < sizeof(_dbgBg); ++i) {
        _dbgBg[i] = 0;
    }
}

void Screen::fill(uint32_t* fb, int xs, int ys, uint32_t col)
{
    const int count = xs * ys;
    for (int i = 0; i < count; ++i) {
        fb[i] = col;
    }
}

void Screen::cell(uint32_t* fb, int xs, int col, int row, int mode,
    uint8_t ch, uint8_t fg, uint8_t bg, const uint8_t* bgLine,
    const uint8_t* scroll, uint8_t bg1, uint8_t bg2, const uint8_t bits[8])
{
    const int x0 = col * 8 * SCALE;
    const int y0 = row * 8 * SCALE;

    /*
     * One pixel of the cell, scaled up to SCALE x SCALE. The fine
     * scroll of $D016 moves every raster line sideways, so the shift
     * comes per source line - pixels that run past the right edge are
     * cut off, the border covers the gap at the left.
     */
    const auto put = [&](int c, int r, uint32_t color) {
        const int shift = scroll[SCREEN_TOP + row * 8 + r] * SCALE;
        for (int sy = 0; sy < SCALE; ++sy) {
            uint32_t* line = fb + (y0 + r * SCALE + sy) * xs + x0;
            for (int sx = 0; sx < SCALE; ++sx) {
                const int x = c * SCALE + sx + shift;
                if (x < WIDTH - x0) {
                    line[x] = color;
                }
            }
        }
    };

    if (mode == MODE_BM_HIRES || mode == MODE_BM_MULTI) {
        /*
         * In the bitmap modes the screen byte carries both colors: the
         * high nibble for the set pixels, the low nibble for the clear
         * ones. Multicolor takes 01 from the high, 10 from the low
         * nibble, 00 from $D021 and 11 from the color RAM (fg).
         */
        const uint32_t hi = PALETTE[(ch >> 4) & 0x0f];
        const uint32_t lo = PALETTE[ch & 0x0f];
        for (int r = 0; r < 8; ++r) {
            const uint8_t byte = bits[r];
            if (mode == MODE_BM_HIRES) {
                for (int c = 0; c < 8; ++c) {
                    put(c, r, (byte & (0x80 >> c)) ? hi : lo);
                }
            } else {
                const uint32_t pairs[4] = {
                    PALETTE[bgLine[SCREEN_TOP + row * 8 + r] & 0x0f],
                    hi, lo, PALETTE[fg & 0x0f] };
                for (int p = 0; p < 4; ++p) {
                    const uint32_t color = pairs[(byte >> (6 - p * 2)) & 0x03];
                    put(p * 2, r, color);
                    put(p * 2 + 1, r, color);
                }
            }
        }
        return;
    }

    /* Text modes: the character ROM already holds the reverse images
     * for the codes 128-255, so both halves work the same way here. */
    const uint32_t fgCol = PALETTE[fg & 0x0f];
    if (mode == MODE_TX_MULTI && (fg & 0x08)) {
        /*
         * Multicolor cell: bit 3 of the color RAM selects it per
         * character, not the screen code. The pairs take their colors
         * from $D021 (00), $D022 (01), $D023 (10) and the color RAM
         * bits 0-2 (11), two bits make one pixel of double width.
         * $D021 can change from line to line with a raster split.
         */
        for (int r = 0; r < 8; ++r) {
            const uint8_t b = (bg != NO_ECM)
                ? bg : static_cast<uint8_t>(
                    bgLine[SCREEN_TOP + row * 8 + r] & 0x0f);
            const uint32_t pairs[4] = { PALETTE[b],
                                        PALETTE[bg1 & 0x0f],
                                        PALETTE[bg2 & 0x0f],
                                        PALETTE[fg & 0x07] };
            const uint8_t byte = bits[r];
            for (int p = 0; p < 4; ++p) {
                const uint32_t color = pairs[(byte >> (6 - p * 2)) & 0x03];
                put(p * 2, r, color);
                put(p * 2 + 1, r, color);
            }
        }
        return;
    }

    for (int r = 0; r < 8; ++r) {
        const uint8_t b = (bg != NO_ECM)
            ? bg : static_cast<uint8_t>(
                bgLine[SCREEN_TOP + row * 8 + r] & 0x0f);
        const uint32_t bgCol = PALETTE[b];
        for (int c = 0; c < 8; ++c) {
            put(c, r, (bits[r] & (0x80 >> c)) ? fgCol : bgCol);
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

    /*
     * $D011 bit 5 selects the bitmap, bit 6 the extended color mode,
     * $D016 bit 4 the multicolor. ECM only changes the background of
     * the plain text mode; the combinations with multicolor or bitmap
     * are vanishingly rare and draw like the mode without it.
     */
    const uint8_t ctrl1 = vic.reg(0x11);
    const uint8_t ctrl2 = vic.reg(0x16);
    const bool bmm = (ctrl1 & 0x20) != 0;
    const bool ecm = (ctrl1 & 0x40) != 0;
    const bool mcm = (ctrl2 & 0x10) != 0;
    const int mode = bmm ? (mcm ? MODE_BM_MULTI : MODE_BM_HIRES)
                         : (mcm ? MODE_TX_MULTI : MODE_TX_HIRES);
    const bool useEcm = ecm && !bmm && !mcm;

    const uint8_t border = vic.border();
    const uint8_t background = vic.background();
    const uint8_t bg1 = vic.reg(0x22);
    const uint8_t bg2 = vic.reg(0x23);

    /*
     * The background color and the fine scroll of every raster line:
     * games split the picture with raster interrupts, so replay the
     * register writes of the frame onto the lines they happened at.
     * The buffers of the frame are cleared after the replay.
     */
    uint8_t bgLine[VIC_LINES];
    uint8_t scrollLine[VIC_LINES];
    const unsigned splits = vic.splitCount();
    const Vic::Split* split = vic.splits();
    unsigned first = 0;
    while (first < splits && split[first].reg != 0x21) {
        ++first;
    }
    const uint8_t bgBase = (first < splits)
        ? static_cast<uint8_t>(split[first].old & 0x0f) : background;
    unsigned firstScroll = 0;
    while (firstScroll < splits && split[firstScroll].reg != 0x16) {
        ++firstScroll;
    }
    const uint8_t scrollBase = (firstScroll < splits)
        ? static_cast<uint8_t>(split[firstScroll].old & 0x07)
        : static_cast<uint8_t>(ctrl2 & 0x07);
    for (int line = 0; line < VIC_LINES; ++line) {
        bgLine[line] = bgBase;
        scrollLine[line] = scrollBase;
    }
    for (unsigned i = 0; i < splits; ++i) {
        if (split[i].reg != 0x21 && split[i].reg != 0x16) {
            continue;
        }
        const uint8_t which = split[i].reg;
        unsigned end = VIC_LINES;
        for (unsigned j = i + 1; j < splits; ++j) {
            if (split[j].reg == which) {
                if (split[j].line > split[i].line) {
                    end = split[j].line;
                }
                break;
            }
        }
        for (unsigned line = split[i].line; line < end; ++line) {
            if (which == 0x21) {
                bgLine[line] = static_cast<uint8_t>(split[i].value & 0x0f);
            } else {
                scrollLine[line] = static_cast<uint8_t>(split[i].value & 0x07);
            }
        }
    }
    /*
     * A changed split pattern touches many cells: redraw them all.
     * The scroll is handled per row below - it changes with nearly
     * every frame and must not force a full redraw.
     */
    uint32_t splitHash = 2166136261u;
    for (int line = SCREEN_TOP; line < SCREEN_TOP + SCREEN_LINES; ++line) {
        splitHash = (splitHash ^ bgLine[line]) * 16777619u;
    }
    uint8_t rowShift[ROWS];
    for (int row = 0; row < ROWS; ++row) {
        uint8_t h = 0;
        for (int r = 0; r < 8; ++r) {
            h = static_cast<uint8_t>(h * 3 + scrollLine[SCREEN_TOP + row * 8 + r]);
        }
        rowShift[row] = h;
    }
    _dbgBg[0] = bgLine[SCREEN_TOP];
    _dbgBg[1] = bgLine[187];
    _dbgBg[2] = bgLine[200];
    _dbgBg[3] = bgLine[250];

    /* CSEL off means 38 columns: the border eats one at each side. */
    const bool csel = (ctrl2 & 0x08) != 0;
    const bool all = !_valid || border != _oldBorder
                             || background != _oldBackground
                             || bg1 != _oldBg[0] || bg2 != _oldBg[1]
                             || splitHash != _oldSplitHash
                             || mode != _oldMode
                             || (csel ? 1 : 0) != _oldCsel
                             || vic.reg(0x02) != _oldEcm[0]
                             || vic.reg(0x03) != _oldEcm[1]
                             || vic.reg(0x04) != _oldEcm[2];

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
     * 1-3, both relative to the 16 KiB bank CIA2 port A selects. The
     * bitmap sits at bit 3 of $D018 instead of the character set.
     */
    const uint8_t bank = static_cast<uint8_t>(~cia2PortA & 0x03);
    const uint8_t video = vic.reg(0x18);
    const uint16_t screenBase = static_cast<uint16_t>(
        (bank << 14) | (((video >> 4) & 0x0f) << 10));
    const uint16_t charBase = static_cast<uint16_t>(
        (bank << 14) | (((video >> 1) & 0x07) << 11));
    const uint16_t bitmapBase = static_cast<uint16_t>(
        (bank << 14) | ((video & 0x08) ? 0x2000 : 0x0000));

    /*
     * The bases belong into the cell comparison: a switched character
     * set (SHIFT+C=) or another bank changes every glyph without a
     * single screen code changing - without this the cells would be
     * kept and the switch stays invisible on the screen.
     */
    const uint16_t srcBase = bmm ? bitmapBase : charBase;
    const bool base = screenBase != _oldScreenBase
                   || srcBase != _oldCharBase;

    _oldEcm[0] = vic.reg(0x02);
    _oldEcm[1] = vic.reg(0x03);
    _oldEcm[2] = vic.reg(0x04);

    uint32_t* const picture = fb + top * xs + left;

    /*
     * The sprite rectangles of this frame, merged with the ones of
     * the last call: their cells must be drawn again, the old spot
     * has to lose the sprite and the new one needs the picture
     * behind it before the sprite goes on top.
     */
    const uint8_t sprEnable = vic.reg(0x15);
    const uint8_t sprXmsb = vic.reg(0x10);
    uint16_t sprNew[8][4];
    uint16_t sprBox[8][4];
    for (int s = 0; s < 8; ++s) {
        uint16_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if ((sprEnable >> s) & 1) {
            const int sx = vic.reg(s * 2) | (((sprXmsb >> s) & 1) << 8);
            const int sy = vic.reg(s * 2 + 1);
            int ax = (sx - 24) * SCALE;
            int ay = (sy - 51) * SCALE;
            int bx = ax + 24 * (((vic.reg(0x1d) >> s) & 1) ? 2 : 1) * SCALE;
            int by = ay + 21 * (((vic.reg(0x17) >> s) & 1) ? 2 : 1) * SCALE;
            if (ax < 0) { ax = 0; }
            if (ay < 0) { ay = 0; }
            if (bx > WIDTH) { bx = WIDTH; }
            if (by > HEIGHT) { by = HEIGHT; }
            if (ax < bx && ay < by) {
                x0 = static_cast<uint16_t>(ax);
                y0 = static_cast<uint16_t>(ay);
                x1 = static_cast<uint16_t>(bx);
                y1 = static_cast<uint16_t>(by);
            }
        }
        sprNew[s][0] = x0;
        sprNew[s][1] = y0;
        sprNew[s][2] = x1;
        sprNew[s][3] = y1;
        const uint16_t* old = _oldSprBox[s];
        if (old[2] > old[0] && x1 > x0) {
            sprBox[s][0] = (old[0] < x0) ? old[0] : x0;
            sprBox[s][1] = (old[1] < y0) ? old[1] : y0;
            sprBox[s][2] = (old[2] > x1) ? old[2] : x1;
            sprBox[s][3] = (old[3] > y1) ? old[3] : y1;
        } else if (old[2] > old[0]) {
            for (int k = 0; k < 4; ++k) {
                sprBox[s][k] = old[k];
            }
        } else {
            sprBox[s][0] = x0;
            sprBox[s][1] = y0;
            sprBox[s][2] = x1;
            sprBox[s][3] = y1;
        }
    }

    for (int row = 0; row < ROWS; ++row) {
        for (int col = 0; col < COLS; ++col) {
            const int i = row * COLS + col;
            const uint8_t ch = mem.vicRead(
                static_cast<uint16_t>(screenBase + i));
            const uint8_t fg = static_cast<uint8_t>(mem.color(i) & 0x0f);

            /*
             * The eight source bytes: the bitmap at the screen
             * position in the bitmap modes, the character set in the
             * text modes (in ECM the index drops the two background
             * bits). They are part of the comparison, a changed
             * character set redraws the cell even without a new screen
             * code.
             */
            uint16_t src;
            if (bmm) {
                src = static_cast<uint16_t>(srcBase + i * 8);
            } else {
                const uint8_t idx = useEcm
                    ? static_cast<uint8_t>(ch & 0x3f) : ch;
                src = static_cast<uint16_t>(srcBase + idx * 8);
            }
            uint8_t bits[8];
            uint64_t sig = 0;
            for (int r = 0; r < 8; ++r) {
                bits[r] = mem.vicRead(static_cast<uint16_t>(src + r));
                sig = (sig << 8) | bits[r];
            }

            /*
             * The sprites cover cells: everything under the old or
             * the new rectangle is drawn again, no matter whether
             * the cell itself changed.
             */
            bool spr = false;
            const int cx0 = col * 8 * SCALE;
            const int cy0 = row * 8 * SCALE;
            for (int s = 0; s < 8 && !spr; ++s) {
                const uint16_t* b = sprBox[s];
                spr = b[2] > b[0] && b[0] < cx0 + 8 * SCALE && b[2] > cx0
                   && b[1] < cy0 + 8 * SCALE && b[3] > cy0;
            }

            if (!all && !base && !spr && rowShift[row] == _oldRowShift[row]
                    && ch == _oldChar[i] && fg == _oldColor[i]
                    && sig == _oldBits[i]) {
                continue;
            }
            const uint8_t bg = useEcm
                ? static_cast<uint8_t>(vic.reg(2 + (ch >> 6)) & 0x0f)
                : NO_ECM;
            cell(picture, xs, col, row, mode, ch, fg, bg, bgLine, scrollLine,
                 bg1, bg2, bits);
            _oldChar[i] = ch;
            _oldColor[i] = fg;
            _oldBits[i] = sig;
        }
    }

    /*
     * With CSEL off the border covers the outermost column at each
     * side, the picture is 38 characters wide. With 40 columns the
     * fine scroll opens a gap at the left edge, the background color
     * of the line shines through it.
     */
    const int winX0 = csel ? 0 : 8 * SCALE;
    const int winX1 = csel ? WIDTH : 312 * SCALE;
    if (!csel) {
        const uint32_t col = PALETTE[border];
        for (int y = 0; y < HEIGHT; ++y) {
            uint32_t* line = picture + y * xs;
            for (int x = 0; x < winX0; ++x) {
                line[x] = col;
            }
            for (int x = winX1; x < WIDTH; ++x) {
                line[x] = col;
            }
        }
    } else {
        for (int y = 0; y < HEIGHT; ++y) {
            const int srcLine = SCREEN_TOP + y / SCALE;
            const int gap = scrollLine[srcLine] * SCALE;
            if (gap == 0) {
                continue;
            }
            const uint32_t col = PALETTE[bgLine[srcLine] & 0x0f];
            uint32_t* line = picture + y * xs;
            for (int x = 0; x < gap; ++x) {
                line[x] = col;
            }
        }
    }

    /*
     * The eight sprites: 24x21 source pixels each, doubled when the
     * expansion bits say so, two bits per pixel in multicolor. The
     * pointer at $07F8 in the current bank names the 63 bytes of the
     * sprite data. What a sprite touches of the picture ends up in
     * $D01F, what it touches of another sprite in $D01E.
     */
    uint8_t collE = 0;
    uint8_t collF = 0;
    int sprX[8], sprY[8], sprW[8], sprH[8];
    bool sprOn[8], sprMc[8], sprBack[8];
    uint8_t sprCol[8];
    uint8_t sprRaw[8][63];
    for (int s = 0; s < 8; ++s) {
        sprOn[s] = ((sprEnable >> s) & 1) != 0;
        if (!sprOn[s]) {
            continue;
        }
        sprX[s] = vic.reg(s * 2) | (((sprXmsb >> s) & 1) << 8);
        sprY[s] = vic.reg(s * 2 + 1);
        sprW[s] = 24 * (((vic.reg(0x1d) >> s) & 1) ? 2 : 1);
        sprH[s] = 21 * (((vic.reg(0x17) >> s) & 1) ? 2 : 1);
        sprMc[s] = ((vic.reg(0x1c) >> s) & 1) != 0;
        sprBack[s] = ((vic.reg(0x1b) >> s) & 1) != 0;
        sprCol[s] = static_cast<uint8_t>(vic.reg(0x27 + s) & 0x0f);
        const uint8_t ptr = mem.vicRead(
            static_cast<uint16_t>((bank << 14) | 0x07f8 | s));
        const uint16_t data = static_cast<uint16_t>((bank << 14) | (ptr << 6));
        for (int b = 0; b < 63; ++b) {
            sprRaw[s][b] = mem.vicRead(static_cast<uint16_t>(data + b));
        }
    }

    /* Is a source pixel of the sprite set? rx/ry are relative. */
    const auto opaque = [&](int s, int rx, int ry) -> bool {
        if (rx < 0 || ry < 0) {
            return false;
        }
        const int dx = sprW[s] / 24;
        const int dy = sprH[s] / 21;
        const int sx = rx / dx;
        const int sy = ry / dy;
        if (sx > 23 || sy > 20) {
            return false;
        }
        const uint8_t byte = sprRaw[s][sy * 3 + (sx >> 3)];
        if (sprMc[s]) {
            return ((byte >> (6 - ((sx >> 1) << 1))) & 0x03) != 0;
        }
        return (byte & (0x80 >> (sx & 7))) != 0;
    };

    /*
     * Is the picture pixel at this spot set? The cell under it is
     * fetched once and kept: sprites walk over few cells, so the
     * cache pays off. A pair of multicolor modes counts as set when
     * it is not 00, a hires pixel when its bit is one.
     */
    int fgCol = -1;
    int fgRow = -1;
    uint8_t fgBits[8];
    uint8_t fgColor = 0;
    const auto gfxFg = [&](int px, int py) -> bool {
        if (px < 0 || px >= WIDTH || py < 0 || py >= HEIGHT) {
            return false;
        }
        const int col = px / (8 * SCALE);
        const int row = py / (8 * SCALE);
        const int cx = (px / SCALE) % 8;
        const int cy = (py / SCALE) % 8;
        if (col != fgCol || row != fgRow) {
            fgCol = col;
            fgRow = row;
            const int i = row * COLS + col;
            const uint8_t ch = mem.vicRead(
                static_cast<uint16_t>(screenBase + i));
            fgColor = mem.color(i);
            uint16_t src;
            if (bmm) {
                src = static_cast<uint16_t>(srcBase + i * 8);
            } else {
                const uint8_t idx = useEcm
                    ? static_cast<uint8_t>(ch & 0x3f) : ch;
                src = static_cast<uint16_t>(srcBase + idx * 8);
            }
            for (int r = 0; r < 8; ++r) {
                fgBits[r] = mem.vicRead(static_cast<uint16_t>(src + r));
            }
        }
        if (mode == MODE_BM_MULTI || (mode == MODE_TX_MULTI && (fgColor & 0x08))) {
            return ((fgBits[cy] >> (6 - ((cx >> 1) << 1))) & 0x03) != 0;
        }
        return (fgBits[cy] & (0x80 >> cx)) != 0;
    };

    const uint32_t mcCols[2] = { PALETTE[vic.reg(0x25) & 0x0f],
                                 PALETTE[vic.reg(0x26) & 0x0f] };
    for (int s = 0; s < 8; ++s) {
        if (!sprOn[s]) {
            continue;
        }
        const int dx = sprW[s] / 24;
        const int dy = sprH[s] / 21;
        const int ox = (sprX[s] - 24) * SCALE;
        const int oy = (sprY[s] - 51) * SCALE;
        const uint32_t color = PALETTE[sprCol[s]];
        bool hitBg = false;
        for (int sr = 0; sr < 21; ++sr) {
            const int y = oy + sr * dy * SCALE;
            if (y + dy * SCALE <= 0 || y >= HEIGHT) {
                continue;
            }
            for (int sb = 0; sb < 3; ++sb) {
                const uint8_t byte = sprRaw[s][sr * 3 + sb];
                const int parts = sprMc[s] ? 4 : 8;
                for (int p = 0; p < parts; ++p) {
                    int x, w;
                    uint32_t col;
                    if (sprMc[s]) {
                        const int pair = (byte >> (6 - p * 2)) & 0x03;
                        if (pair == 0) {
                            continue;
                        }
                        x = ox + (sb * 4 + p * 2) * dx * SCALE;
                        w = 2 * dx * SCALE;
                        col = (pair == 1) ? mcCols[0]
                           : (pair == 2) ? color : mcCols[1];
                    } else {
                        if ((byte & (0x80 >> p)) == 0) {
                            continue;
                        }
                        x = ox + (sb * 8 + p) * dx * SCALE;
                        w = dx * SCALE;
                        col = color;
                    }
                    const int h = dy * SCALE;
                    for (int yy = y; yy < y + h; ++yy) {
                        if (yy < 0 || yy >= HEIGHT) {
                            continue;
                        }
                        uint32_t* line = picture + yy * xs;
                        for (int xx = x; xx < x + w; ++xx) {
                            if (xx < winX0 || xx >= winX1) {
                                continue;
                            }
                            if (!hitBg || sprBack[s]) {
                                const bool fg = gfxFg(xx, yy);
                                if (fg) {
                                    hitBg = true;
                                    if (sprBack[s]) {
                                        continue;
                                    }
                                }
                            }
                            line[xx] = col;
                        }
                    }
                }
            }
        }
        if (hitBg) {
            collF = static_cast<uint8_t>(collF | (1 << s));
        }
    }

    /* The sprite against sprite collisions, pixel by pixel. */
    for (int a = 0; a < 8; ++a) {
        if (!sprOn[a]) {
            continue;
        }
        for (int b = a + 1; b < 8; ++b) {
            if (!sprOn[b]) {
                continue;
            }
            const int ox0 = (sprX[a] > sprX[b]) ? sprX[a] : sprX[b];
            const int ox1 = (sprX[a] + sprW[a] < sprX[b] + sprW[b])
                ? sprX[a] + sprW[a] : sprX[b] + sprW[b];
            const int oy0 = (sprY[a] > sprY[b]) ? sprY[a] : sprY[b];
            const int oy1 = (sprY[a] + sprH[a] < sprY[b] + sprH[b])
                ? sprY[a] + sprH[a] : sprY[b] + sprH[b];
            if (ox0 >= ox1 || oy0 >= oy1) {
                continue;
            }
            for (int ry = oy0; ry < oy1; ++ry) {
                bool done = false;
                for (int rx = ox0; rx < ox1; ++rx) {
                    if (opaque(a, rx - sprX[a], ry - sprY[a])
                            && opaque(b, rx - sprX[b], ry - sprY[b])) {
                        collE = static_cast<uint8_t>(
                            collE | (1 << a) | (1 << b));
                        done = true;
                        break;
                    }
                }
                if (done) {
                    break;
                }
            }
        }
    }
    vic.collide(collE, collF);

    _oldBorder = border;
    _oldBackground = background;
    _oldBg[0] = bg1;
    _oldBg[1] = bg2;
    _oldSplitHash = splitHash;
    _oldMode = static_cast<uint8_t>(mode);
    _oldScreenBase = screenBase;
    _oldCharBase = srcBase;
    _oldCsel = csel ? 1 : 0;
    for (int row = 0; row < ROWS; ++row) {
        _oldRowShift[row] = rowShift[row];
    }
    for (int s = 0; s < 8; ++s) {
        for (int k = 0; k < 4; ++k) {
            _oldSprBox[s][k] = sprNew[s][k];
        }
    }
    vic.clearSplits();
    _valid = true;
}

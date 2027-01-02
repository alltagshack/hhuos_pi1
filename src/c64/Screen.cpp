#include "c64/Screen.hpp"

#include "c64/Memory.hpp"
#include "c64/Vic.hpp"
#include "devices/VESA.hpp"
#include "libs/Graphics.hpp"

namespace {

/*
 * The VIC-II colours VICE 3.9 renders with.  Its built-in palette is
 * computed from YUV measurements at runtime (vicii-color.c,
 * TOBIAS_COLORS) and matches none of the shipped .vpl files, so these
 * values were read back from VICE's own output: one screenshot per
 * $D020 value, taking the 16 entry palette out of the 4 bpp BMP.  The
 * six colours that also show up in the bubble_bobble reference frame
 * match exactly, which cross-checks the extraction.
 *
 * This replaces the old Pepto table: with Pepto every non black/white
 * pixel of the reference screenshots was off by 6..117 per channel.
 *
 * RGB_24 matches the BGR pixel order of the framebuffer, so the value
 * can be stored as it is.
 */
const uint32_t PALETTE[16] = {
    RGB_24(0x00, 0x00, 0x00), /* 0 black        */
    RGB_24(0xff, 0xff, 0xff), /* 1 white        */
    RGB_24(0xaf, 0x3c, 0x58), /* 2 red          */
    RGB_24(0x7e, 0xf3, 0xd6), /* 3 cyan         */
    RGB_24(0xaa, 0x40, 0xf5), /* 4 purple       */
    RGB_24(0x62, 0xd5, 0x32), /* 5 green        */
    RGB_24(0x2c, 0x3d, 0xec), /* 6 blue         */
    RGB_24(0xff, 0xff, 0x46), /* 7 yellow       */
    RGB_24(0xb7, 0x63, 0x1e), /* 8 orange       */
    RGB_24(0x77, 0x53, 0x00), /* 9 brown        */
    RGB_24(0xee, 0x7b, 0x95), /* 10 light red   */
    RGB_24(0x62, 0x62, 0x62), /* 11 dark gray   */
    RGB_24(0x94, 0x94, 0x94), /* 12 gray        */
    RGB_24(0xb7, 0xff, 0x86), /* 13 light green */
    RGB_24(0x73, 0x85, 0xff), /* 14 light blue  */
    RGB_24(0xcd, 0xcd, 0xcd)  /* 15 light gray  */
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
    : _oldBorder(0), _oldCsel(0xff), _valid(false)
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
    for (unsigned i = 0; i < sizeof(_oldBgRow); ++i) {
        _oldBgRow[i] = 0;
    }
    for (unsigned i = 0; i < sizeof(_oldRowShift); ++i) {
        _oldRowShift[i] = 0;
    }
    for (int row = 0; row < ROWS; ++row) {
        _oldRowScreenBase[row] = 0;
        _oldRowSrcBase[row] = 0;
        _oldRowMode[row] = 0xff;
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
    /*
     * The picture lives in its own region of the virtual screen; the
     * display flips between shell and C64 with a y offset call, so
     * both screens stay intact. Without a third region (firmware
     * clamped the size) the C64 shares the shell screen as before.
     */
    uint32_t* const fb = reinterpret_cast<uint32_t*>(
        VESA::me().surface(VESA::C64_REGION));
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

    const uint8_t border = vic.border();
    const uint8_t background = vic.background();
    const uint8_t bg1 = vic.reg(0x22);
    const uint8_t bg2 = vic.reg(0x23);

    /*
     * $D018 holds the screen at bits 4-7 and the character set at bits
     * 1-3, both relative to the 16 KiB bank CIA2 port A selects. The
     * bitmap sits at bit 3 of $D018 instead of the character set.
     */
    const uint8_t bank = static_cast<uint8_t>(~cia2PortA & 0x03);
    /* The current release of $D018 for the sprite pointer fetch below;
     * the per-line values come from the split log during the replay. */
    const uint16_t screenBase = static_cast<uint16_t>(
        (bank << 14) | (((vic.reg(0x18) >> 4) & 0x0f) << 10));

    /*
     * Replay the register log of the frame in raster order, starting
     * at the line the frame began at (the log wraps at 311). Every
     * line gets the background color, fine scroll and $D018 base of
     * that moment, and whenever a sprite's Y position comes up that
     * sprite starts again with the position, size and data pointer of
     * that moment - that is how a game shows more than eight sprites
     * by reloading them in raster interrupts (multiplexing).
     */
    uint8_t bgLine[VIC_LINES];
    uint8_t scrollLine[VIC_LINES];
    uint8_t videoLine[VIC_LINES];
    uint8_t ctrl2Line[VIC_LINES];
    struct Seg {
        uint8_t s;     ///< sprite 0..7
        uint16_t x;    ///< sprite X, 0..511
        uint8_t y;     ///< raster line the sprite starts at
        uint8_t w, h;  ///< source size: 24/48 and 21/42
        uint8_t mc;    ///< multicolor bit of the sprite
        uint8_t back;  ///< priority behind the picture
        uint8_t ptr;   ///< sprite data pointer
        uint8_t col;   ///< sprite color $D027+s
    };
    static const unsigned SEGS = 40;
    Seg segs[SEGS];
    unsigned segCount = 0;

    /*
     * The register state at the start of the frame: the current
     * values with this frame's writes undone in reverse order.
     */
    uint8_t st[0x48];
    for (int r = 0; r <= 0x10; ++r) {
        st[r] = vic.reg(r);
    }
    st[0x15] = vic.reg(0x15);
    st[0x17] = vic.reg(0x17);
    st[0x18] = vic.reg(0x18);
    st[0x1b] = vic.reg(0x1b);
    st[0x1c] = vic.reg(0x1c);
    st[0x1d] = vic.reg(0x1d);
    for (int s = 0; s < 8; ++s) {
        st[0x27 + s] = vic.reg(0x27 + s);
    }
    /*
     * The sprite pointers sit at screen matrix base + $3F8, not at a
     * fixed $07F8: VICE reads them at ((regs[0x18] & 0xf0) << 6) +
     * 0x3f8 + num, which only lands on $07F8 for a matrix at $0400.
     * bubble_bobble keeps its matrix at $5000, so its pointers are at
     * $53F8 - reading $47F8 there yields unrelated bytes and the
     * sprites turn into noise.
     */
    const uint16_t ptrBase = static_cast<uint16_t>(screenBase | 0x3f8);
    for (int p = 0; p < 8; ++p) {
        st[0x40 + p] = mem.vicRead(
            static_cast<uint16_t>(ptrBase | p));
    }
    uint8_t bg = background;
    uint8_t ctrl2v = ctrl2;
    uint8_t scrollv = static_cast<uint8_t>(ctrl2v & 0x07);
    const unsigned splits = vic.splitCount();
    const Vic::Split* split = vic.splits();
    for (unsigned i = splits; i-- > 0;) {
        const uint8_t reg = split[i].reg;
        if (reg == 0x21) {
            bg = static_cast<uint8_t>(split[i].old & 0x0f);
        } else if (reg == 0x16) {
            ctrl2v = split[i].old;
            scrollv = static_cast<uint8_t>(ctrl2v & 0x07);
        } else if (reg != 0x20 && reg < 0x48) {
            st[reg] = split[i].old;
        }
    }

    /*
     * Walk the frame line by line and apply the writes as they come.
     * A sprite is already displaying when its Y is changed, so it
     * keeps its old position until that display window has passed.
     */
    uint16_t activeUntil[8];
    for (int s = 0; s < 8; ++s) {
        activeUntil[s] = 0;
    }
    unsigned wi = 0;
    const unsigned startLine = vic.startLine();
    for (unsigned k = 0; k < VIC_LINES; ++k) {
        const unsigned line = (startLine + k) % VIC_LINES;
        while (wi < splits && split[wi].line == line) {
            const uint8_t reg = split[wi].reg;
            if (reg == 0x21) {
                bg = static_cast<uint8_t>(split[wi].value & 0x0f);
            } else if (reg == 0x16) {
                ctrl2v = split[wi].value;
                scrollv = static_cast<uint8_t>(ctrl2v & 0x07);
            } else if (reg != 0x20 && reg < 0x48) {
                st[reg] = split[wi].value;
            }
            ++wi;
        }
        bgLine[line] = bg;
        scrollLine[line] = scrollv;
        videoLine[line] = st[0x18];
        ctrl2Line[line] = ctrl2v;
        for (int s = 0; s < 8; ++s) {
            if (((st[0x15] >> s) & 1) == 0 || line < activeUntil[s]
                    || st[s * 2 + 1] != line || segCount >= SEGS) {
                continue;
            }
            Seg& g = segs[segCount++];
            g.s = static_cast<uint8_t>(s);
            g.x = static_cast<uint16_t>(
                st[s * 2] | (((st[0x10] >> s) & 1) << 8));
            g.y = static_cast<uint8_t>(line);
            g.w = static_cast<uint8_t>(
                24 * (((st[0x1d] >> s) & 1) ? 2 : 1));
            g.h = static_cast<uint8_t>(
                21 * (((st[0x17] >> s) & 1) ? 2 : 1));
            g.mc = static_cast<uint8_t>((st[0x1c] >> s) & 1);
            g.back = static_cast<uint8_t>((st[0x1b] >> s) & 1);
            g.ptr = st[0x40 + s];
            g.col = static_cast<uint8_t>(st[0x27 + s] & 0x0f);
            activeUntil[s] = static_cast<uint16_t>(line + g.h);
        }
    }
    /*
     * The background of every row: a raster split that moved by one
     * line must not redraw the whole picture, only the rows whose
     * lines really changed. The scroll is handled the same way per
     * row - it changes with nearly every frame.
     */
    uint8_t bgRow[ROWS];
    for (int row = 0; row < ROWS; ++row) {
        uint32_t h = 2166136261u;
        for (int r = 0; r < 8; ++r) {
            h = (h ^ bgLine[SCREEN_TOP + row * 8 + r]) * 16777619u;
        }
        bgRow[row] = static_cast<uint8_t>(h ^ (h >> 16));
    }
    uint8_t rowShift[ROWS];
    for (int row = 0; row < ROWS; ++row) {
        uint8_t h = 0;
        for (int r = 0; r < 8; ++r) {
            h = static_cast<uint8_t>(h * 3 + scrollLine[SCREEN_TOP + row * 8 + r]);
        }
        rowShift[row] = h;
    }
    /*
     * $D018 can change inside a frame as well: tower_toppler shows the
     * HUD rows from $7000 and switches to the score table at $7400 at
     * raster line 80. Remember the bases at the first line of every
     * character row - the VIC latches the screen code for a row there,
     * so a switch inside a row (line 80 is in row 3) does not affect
     * the glyphs already being fetched for that row.
     */
    uint16_t rowScreenBase[ROWS];
    uint16_t rowSrcBase[ROWS];
    uint8_t rowMode[ROWS];
    bool useEcmRow[ROWS];
    bool base = false;
    bool modeDiff = false;
    for (int row = 0; row < ROWS; ++row) {
        const unsigned line = SCREEN_TOP + row * 8;
        const uint8_t video = videoLine[line];
        rowScreenBase[row] = static_cast<uint16_t>(
            (bank << 14) | (((video >> 4) & 0x0f) << 10));
        const uint16_t charBase = static_cast<uint16_t>(
            (bank << 14) | (((video >> 1) & 0x07) << 11));
        const uint16_t bitmapBase = static_cast<uint16_t>(
            (bank << 14) | ((video & 0x08) ? 0x2000 : 0x0000));
        rowSrcBase[row] = bmm ? bitmapBase : charBase;
        if (rowScreenBase[row] != _oldRowScreenBase[row]
                || rowSrcBase[row] != _oldRowSrcBase[row]) {
            base = true;
        }
        /*
         * $D016 bit 4 (MCM) can be switched per raster line as well:
         * jumpman_jr draws its level in multicolor bitmap mode but
         * sets the status rows to hires bitmap so the two screen
         * nibbles become foreground and background of the text.
         */
        const bool mcmRow = (ctrl2Line[line] & 0x10) != 0;
        rowMode[row] = static_cast<uint8_t>(
            bmm ? (mcmRow ? MODE_BM_MULTI : MODE_BM_HIRES)
                : (mcmRow ? MODE_TX_MULTI : MODE_TX_HIRES));
        useEcmRow[row] = ecm && !bmm && !mcmRow;
        if (rowMode[row] != _oldRowMode[row]) {
            modeDiff = true;
        }
    }
    _dbgBg[0] = bgLine[SCREEN_TOP];
    _dbgBg[1] = bgLine[187];
    _dbgBg[2] = bgLine[200];
    _dbgBg[3] = bgLine[250];

    /* CSEL off means 38 columns: the border eats one at each side. */
    const bool csel = (ctrl2 & 0x08) != 0;
    const bool all = !_valid || border != _oldBorder
                             || bg1 != _oldBg[0] || bg2 != _oldBg[1]
                             || modeDiff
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

    _oldEcm[0] = vic.reg(0x02);
    _oldEcm[1] = vic.reg(0x03);
    _oldEcm[2] = vic.reg(0x04);

    uint32_t* const picture = fb + top * xs + left;

    /*
     * The rectangles the sprites cover this frame, merged with the
     * ones of the last call: their cells must be drawn again, the old
     * spot has to lose the sprite and the new one needs the picture
     * behind it before the sprite goes on top. A sprite may start at
     * several places in one frame (multiplexing), all of them count.
     */
    uint16_t sprNew[8][4];
    uint16_t sprBox[8][4];
    for (int s = 0; s < 8; ++s) {
        int ax = 0, ay = 0, bx = 0, by = 0;
        bool any = false;
        for (unsigned gi = 0; gi < segCount; ++gi) {
            const Seg& g = segs[gi];
            if (g.s != s) {
                continue;
            }
            int px0 = (g.x - 24) * SCALE;
            /* Picture row 0 is screen row 0; VICE puts a sprite whose Y
             * register is N on row N-50 (measured: Y=$60 landed on row
             * 46, X=$80 on column 104), so the origin of the sprite is
             * one line lower than the display window's. */
            int py0 = (g.y - 50) * SCALE;
            int px1 = px0 + g.w * SCALE;
            int py1 = py0 + g.h * SCALE;
            if (px0 < 0) { px0 = 0; }
            if (py0 < 0) { py0 = 0; }
            if (px1 > WIDTH) { px1 = WIDTH; }
            if (py1 > HEIGHT) { py1 = HEIGHT; }
            if (px0 >= px1 || py0 >= py1) {
                continue;
            }
            if (!any) {
                ax = px0;
                ay = py0;
                bx = px1;
                by = py1;
                any = true;
            } else {
                if (px0 < ax) { ax = px0; }
                if (py0 < ay) { ay = py0; }
                if (px1 > bx) { bx = px1; }
                if (py1 > by) { by = py1; }
            }
        }
        sprNew[s][0] = static_cast<uint16_t>(ax);
        sprNew[s][1] = static_cast<uint16_t>(ay);
        sprNew[s][2] = static_cast<uint16_t>(bx);
        sprNew[s][3] = static_cast<uint16_t>(by);
        const uint16_t* old = _oldSprBox[s];
        if (old[2] > old[0] && bx > ax) {
            sprBox[s][0] = (old[0] < ax) ? old[0] : static_cast<uint16_t>(ax);
            sprBox[s][1] = (old[1] < ay) ? old[1] : static_cast<uint16_t>(ay);
            sprBox[s][2] = (old[2] > bx) ? old[2] : static_cast<uint16_t>(bx);
            sprBox[s][3] = (old[3] > by) ? old[3] : static_cast<uint16_t>(by);
        } else if (old[2] > old[0]) {
            for (int k = 0; k < 4; ++k) {
                sprBox[s][k] = old[k];
            }
        } else {
            sprBox[s][0] = sprNew[s][0];
            sprBox[s][1] = sprNew[s][1];
            sprBox[s][2] = sprNew[s][2];
            sprBox[s][3] = sprNew[s][3];
        }
    }

    for (int row = 0; row < ROWS; ++row) {
        for (int col = 0; col < COLS; ++col) {
            const int i = row * COLS + col;
            const uint8_t ch = mem.vicRead(
                static_cast<uint16_t>(rowScreenBase[row] + i));
            const uint8_t fg = static_cast<uint8_t>(mem.color(i) & 0x0f);

            /*
             * The eight source bytes: the bitmap at the screen
             * position in the bitmap modes, the character set in the
             * text modes (in ECM the index drops the two background
             * bits). $D018 is taken per character row from the split
             * log: tower_toppler's HUD comes from $7000 on the top
             * rows and the score table from $7400 below line 80. A
             * mid-row base switch does not change a row already being
             * fetched, because the screen code is latched per row.
             * They are part of the comparison, a changed character
             * set redraws the cell even without a new screen code.
             */
            uint16_t src;
            if (bmm) {
                src = static_cast<uint16_t>(rowSrcBase[row] + i * 8);
            } else {
                const uint8_t idx = useEcmRow[row]
                    ? static_cast<uint8_t>(ch & 0x3f) : ch;
                src = static_cast<uint16_t>(rowSrcBase[row] + idx * 8);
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
                    && bgRow[row] == _oldBgRow[row]
                    && ch == _oldChar[i] && fg == _oldColor[i]
                    && sig == _oldBits[i]) {
                continue;
            }
            const uint8_t bg = useEcmRow[row]
                ? static_cast<uint8_t>(vic.reg(2 + (ch >> 6)) & 0x0f)
                : NO_ECM;
            cell(picture, xs, col, row, rowMode[row], ch, fg, bg,
                 bgLine, scrollLine, bg1, bg2, bits);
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
     * The sprite data: 63 bytes at the pointer in $07F8 of the
     * current bank, fetched once per pointer of the frame. What a
     * sprite touches of the picture ends up in $D01F, what it touches
     * of another sprite in $D01E.
     */
    uint8_t collE = 0;
    uint8_t collF = 0;
    uint8_t rawCache[4][63];
    uint8_t rawPtr[4];
    unsigned rawCount = 0;
    const auto rawOf = [&](uint8_t ptr) -> const uint8_t* {
        for (unsigned i = 0; i < rawCount; ++i) {
            if (rawPtr[i] == ptr) {
                return rawCache[i];
            }
        }
        const unsigned slot = (rawCount < 4) ? rawCount++ : 0;
        rawPtr[slot] = ptr;
        const uint16_t data = static_cast<uint16_t>((bank << 14) | (ptr << 6));
        for (int b = 0; b < 63; ++b) {
            rawCache[slot][b] = mem.vicRead(static_cast<uint16_t>(data + b));
        }
        return rawCache[slot];
    };

    /* Is a source pixel of the sprite set? rx/ry are relative. */
    const auto opaque = [&](const Seg& g, int rx, int ry) -> bool {
        if (rx < 0 || ry < 0) {
            return false;
        }
        const int dx = g.w / 24;
        const int dy = g.h / 21;
        const int sx = (dx == 1) ? rx : rx >> 1;
        const int sy = (dy == 1) ? ry : ry >> 1;
        if (sx > 23 || sy > 20) {
            return false;
        }
        const uint8_t byte = rawOf(g.ptr)[sy * 3 + (sx >> 3)];
        if (g.mc) {
            /* Two bits per pixel, four pairs to the byte. */
            return ((byte >> (6 - (((sx >> 1) & 3) << 1))) & 0x03) != 0;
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
                static_cast<uint16_t>(rowScreenBase[row] + i));
            fgColor = mem.color(i);
            uint16_t src;
            if (bmm) {
                src = static_cast<uint16_t>(rowSrcBase[row] + i * 8);
            } else {
                const uint8_t idx = useEcmRow[row]
                    ? static_cast<uint8_t>(ch & 0x3f) : ch;
                src = static_cast<uint16_t>(rowSrcBase[row] + idx * 8);
            }
            for (int r = 0; r < 8; ++r) {
                fgBits[r] = mem.vicRead(static_cast<uint16_t>(src + r));
            }
        }
        if (rowMode[row] == MODE_BM_MULTI
                || (rowMode[row] == MODE_TX_MULTI && (fgColor & 0x08))) {
            return ((fgBits[cy] >> (6 - ((cx >> 1) << 1))) & 0x03) != 0;
        }
        return (fgBits[cy] & (0x80 >> cx)) != 0;
    };

    const uint32_t mcCols[2] = { PALETTE[vic.reg(0x25) & 0x0f],
                                 PALETTE[vic.reg(0x26) & 0x0f] };
    /*
     * Draw the sprites, sprite 7 first and sprite 0 last: on the real
     * chip sprite 0 has the highest priority and covers the others
     * where they overlap. Every start of a sprite (a segment) draws
     * with the size, mode and data of that moment.
     */
    for (int s = 7; s >= 0; --s) {
        for (unsigned gi = 0; gi < segCount; ++gi) {
            const Seg& g = segs[gi];
            if (g.s != s) {
                continue;
            }
            const uint8_t* const raw = rawOf(g.ptr);
            const int dx = g.w / 24;
            const int dy = g.h / 21;
            const int ox = (g.x - 24) * SCALE;
            const int oy = (g.y - 50) * SCALE;
            const uint32_t color = PALETTE[g.col];
            bool hitBg = false;
            for (int sr = 0; sr < 21; ++sr) {
                const int y = oy + sr * dy * SCALE;
                if (y + dy * SCALE <= 0 || y >= HEIGHT) {
                    continue;
                }
                for (int sb = 0; sb < 3; ++sb) {
                    const uint8_t byte = raw[sr * 3 + sb];
                    const int parts = g.mc ? 4 : 8;
                    for (int p = 0; p < parts; ++p) {
                        int x, w;
                        uint32_t col;
                        if (g.mc) {
                            const int pair = (byte >> (6 - p * 2)) & 0x03;
                            if (pair == 0) {
                                continue;
                            }
                            x = ox + (sb * 8 + p * 2) * dx * SCALE;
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
                                if (!hitBg || g.back) {
                                    const bool fg = gfxFg(xx, yy);
                                    if (fg) {
                                        hitBg = true;
                                        if (g.back) {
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
    }

    /*
     * The sprite against sprite collisions, pixel by pixel: only
     * sprites that are displayed on the same raster lines can touch,
     * so the segments are compared in sprite coordinates.
     */
    for (unsigned a = 0; a < segCount; ++a) {
        for (unsigned b = a + 1; b < segCount; ++b) {
            if (segs[a].s == segs[b].s) {
                continue;
            }
            const Seg& ga = segs[a];
            const Seg& gb = segs[b];
            const int ox0 = (ga.x > gb.x) ? ga.x : gb.x;
            const int ox1 = (ga.x + ga.w < gb.x + gb.w)
                ? ga.x + ga.w : gb.x + gb.w;
            const int oy0 = (ga.y > gb.y) ? ga.y : gb.y;
            const int oy1 = (ga.y + ga.h < gb.y + gb.h)
                ? ga.y + ga.h : gb.y + gb.h;
            if (ox0 >= ox1 || oy0 >= oy1) {
                continue;
            }
            for (int ry = oy0; ry < oy1; ++ry) {
                bool done = false;
                for (int rx = ox0; rx < ox1; ++rx) {
                    if (opaque(ga, rx - ga.x, ry - ga.y)
                            && opaque(gb, rx - gb.x, ry - gb.y)) {
                        collE = static_cast<uint8_t>(
                            collE | (1 << ga.s) | (1 << gb.s));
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
    _oldBg[0] = bg1;
    _oldBg[1] = bg2;
    _oldCsel = csel ? 1 : 0;
    for (int row = 0; row < ROWS; ++row) {
        _oldRowShift[row] = rowShift[row];
        _oldBgRow[row] = bgRow[row];
        _oldRowScreenBase[row] = rowScreenBase[row];
        _oldRowSrcBase[row] = rowSrcBase[row];
        _oldRowMode[row] = rowMode[row];
    }
    for (int s = 0; s < 8; ++s) {
        for (int k = 0; k < 4; ++k) {
            _oldSprBox[s][k] = sprNew[s][k];
        }
    }
    vic.clearSplits();
    _valid = true;
}

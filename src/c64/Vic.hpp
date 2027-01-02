#pragma once

#include <stdint.h>

/*
 * MOS 6569/6572 VIC-II, the part the KERNAL and BASIC need: the whole
 * register file, the raster counter with its compare interrupt and the
 * memory pointers of $D018. The picture itself is built by Screen.
 */
class Vic {
public:
    Vic();

    uint8_t read(uint8_t reg);
    void write(uint8_t reg, uint8_t value);

    /// Advance the raster counter by phi2 cycles (63 of them per line).
    void tick(unsigned cycles);

    /// The raster interrupt request line.
    bool irq() const { return (_irqLatch & _irqEnable) != 0; }

    /*
     * The renderer reports what it saw: $D01E gets the sprites that
     * overlapped each other, $D01F the ones that touched the picture.
     * Both stick until the game reads them.
     */
    void collide(uint8_t spriteSprite, uint8_t spriteBg);

    /// Registers the renderer reads directly.
    uint8_t reg(uint8_t i) const { return _reg[i & 0x3f]; }
    uint8_t border() const { return static_cast<uint8_t>(_reg[0x20] & 0x0f); }
    uint8_t background() const { return static_cast<uint8_t>(_reg[0x21] & 0x0f); }
    unsigned raster() const { return _raster; }

    /*
     * A register change of the running frame: games switch the
     * background color or the scroll register on certain raster
     * lines to split the picture, and they reload sprite positions
     * in the middle of the frame (multiplexing). The renderer
     * replays these to build one value per line.
     */
    struct Split {
        uint16_t line;  ///< raster line of the write
        uint8_t reg;    ///< $20 border, $21 background, $16 control,
                        ///< $18 screen/char base, $00-$10 sprite
                        ///< registers, $40+ sprite pointer
        uint8_t value;  ///< value written
        uint8_t old;    ///< value before the write
    };
    static const unsigned SPLITS = 128;
    const Split* splits() const { return _splits; }
    unsigned splitCount() const { return _splitCount; }
    /// Start the next frame's log at the current raster line.
    void clearSplits() { _splitCount = 0; _startLine = _raster; }
    unsigned startLine() const { return _startLine; }

    /// A write the renderer needs to see with its raster line.
    void noteWrite(uint8_t reg, uint8_t value, uint8_t old);

private:
    static const unsigned CYCLES_PER_LINE = 63;
    static const unsigned LINES = 312; ///< PAL: 312 lines, 50 Hz.

    void checkRaster();

    uint8_t _reg[0x40];
    unsigned _lineCycle;
    unsigned _raster;
    uint8_t _irqLatch;
    uint8_t _irqEnable;
    uint8_t _collE; ///< $D01E, sprite against sprite
    uint8_t _collF; ///< $D01F, sprite against the picture
    Split _splits[SPLITS];
    unsigned _splitCount;
    unsigned _startLine; ///< raster line the current log began at
};

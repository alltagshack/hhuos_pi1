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

    /// Registers the renderer reads directly.
    uint8_t reg(uint8_t i) const { return _reg[i & 0x3f]; }
    uint8_t border() const { return static_cast<uint8_t>(_reg[0x20] & 0x0f); }
    uint8_t background() const { return static_cast<uint8_t>(_reg[0x21] & 0x0f); }
    unsigned raster() const { return _raster; }

private:
    static const unsigned CYCLES_PER_LINE = 63;
    static const unsigned LINES = 312; ///< PAL: 312 lines, 50 Hz.

    void checkRaster();

    uint8_t _reg[0x40];
    unsigned _lineCycle;
    unsigned _raster;
    uint8_t _irqLatch;
    uint8_t _irqEnable;
};

#include "c64/Vic.hpp"

namespace {

/*
 * The registers the renderer has to see with their raster line: the
 * sprite positions and sizes (games reload them mid-frame), the
 * background and scroll for raster splits and, from Memory, the
 * sprite data pointers at $40+ in the log.
 */
bool loggedReg(uint8_t reg)
{
    return reg <= 0x10 || reg == 0x15 || reg == 0x17
        || (reg >= 0x1b && reg <= 0x1d)
        || (reg >= 0x27 && reg <= 0x2e)
        || reg == 0x16 || reg == 0x18 || reg == 0x20 || reg == 0x21
        || reg >= 0x40;
}

} // namespace

Vic::Vic()
    : _lineCycle(0), _raster(0), _irqLatch(0), _irqEnable(0),
      _collE(0), _collF(0), _splitCount(0), _startLine(0)
{
    for (unsigned i = 0; i < sizeof(_reg); ++i) {
        _reg[i] = 0;
    }
    /* The values the KERNAL writes during CINT: 25 rows, screen at
     * $0400, characters at $1000, light blue border, blue paper. */
    _reg[0x11] = 0x1b;
    _reg[0x16] = 0xc8;
    _reg[0x18] = 0x14;
    _reg[0x20] = 0x0e;
    _reg[0x21] = 0x06;
}

void Vic::checkRaster()
{
    /* $D011 bit7 is the ninth bit of the raster compare value. */
    const unsigned compare =
        static_cast<unsigned>(((_reg[0x11] & 0x80) << 1) | _reg[0x12]);
    if (_raster == compare) {
        _irqLatch = static_cast<uint8_t>(_irqLatch | 0x01);
    }
}

void Vic::tick(unsigned cycles)
{
    _lineCycle += cycles;
    while (_lineCycle >= CYCLES_PER_LINE) {
        _lineCycle -= CYCLES_PER_LINE;
        _raster = (_raster + 1) % LINES;
        checkRaster();
    }
}

uint8_t Vic::read(uint8_t reg)
{
    switch (reg) {
    case 0x11:
        /* Reading gives the raster MSB in bit7, not the written value. */
        return static_cast<uint8_t>((_reg[0x11] & 0x7f) | ((_raster >> 1) & 0x80));
    case 0x12:
        return static_cast<uint8_t>(_raster & 0xff);
    case 0x16:
        /* The two unused bits read as one. */
        return static_cast<uint8_t>(_reg[0x16] | 0xc0);
    case 0x19:
        return static_cast<uint8_t>(_irqLatch | 0x70 | (irq() ? 0x80 : 0));
    case 0x18:
        /* Bit 0 is not decoded, but it reads back as one (VICE:
         * vicii-mem.c "return vicii.regs[addr] | 0x1"). */
        return static_cast<uint8_t>(_reg[0x18] | 0x01);
    case 0x1a:
        return static_cast<uint8_t>(_irqEnable | 0xf0);
    case 0x1e: {
        /* Sprite collisions, cleared by the read. */
        const uint8_t v = _collE;
        _collE = 0;
        return v;
    }
    case 0x1f: {
        const uint8_t v = _collF;
        _collF = 0;
        return v;
    }
    default:
        /*
         * The color registers of $D020-$D02E return their four bits
         * with the unused upper half set to one.
         */
        if (reg >= 0x20 && reg <= 0x2e) {
            return static_cast<uint8_t>(_reg[reg] | 0xf0);
        }
        /* $D031-$D03F are unused and read as $FF (VICE: vicii-mem.c). */
        if (reg >= 0x31) {
            return 0xff;
        }
        return (reg < 0x40) ? _reg[reg] : 0;
    }
}

void Vic::collide(uint8_t spriteSprite, uint8_t spriteBg)
{
    if (spriteSprite != 0) {
        _collE = static_cast<uint8_t>(_collE | spriteSprite);
        _irqLatch = static_cast<uint8_t>(_irqLatch | 0x02);
    }
    if (spriteBg != 0) {
        _collF = static_cast<uint8_t>(_collF | spriteBg);
        _irqLatch = static_cast<uint8_t>(_irqLatch | 0x04);
    }
}

void Vic::noteWrite(uint8_t reg, uint8_t value, uint8_t old)
{
    if (_splitCount >= SPLITS) {
        return;
    }
    _splits[_splitCount].line = static_cast<uint16_t>(_raster);
    _splits[_splitCount].reg = reg;
    _splits[_splitCount].value = value;
    _splits[_splitCount].old = old;
    ++_splitCount;
}

void Vic::write(uint8_t reg, uint8_t value)
{
    switch (reg) {
    case 0x19:
        /* Write a one to the latch bit to acknowledge the interrupt. */
        _irqLatch = static_cast<uint8_t>(_irqLatch & ~(value & 0x0f));
        break;
    case 0x1a:
        _irqEnable = static_cast<uint8_t>(value & 0x0f);
        break;
    default:
        if (reg < 0x40) {
            /*
             * Splits and sprite reloads: remember line and value so
             * the renderer can put the right state on every line.
             */
            if (loggedReg(reg)) {
                noteWrite(reg, value, _reg[reg]);
            }
            _reg[reg] = value;
        }
        break;
    }
}

#include "c64/Vic.hpp"

Vic::Vic()
    : _lineCycle(0), _raster(0), _irqLatch(0), _irqEnable(0)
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
    case 0x19:
        return static_cast<uint8_t>(_irqLatch | (irq() ? 0x80 : 0));
    case 0x1a:
        return static_cast<uint8_t>(_irqEnable | 0xf0);
    case 0x1e:
    case 0x1f:
        return 0; /* sprite collisions, cleared by a read */
    default:
        return (reg < 0x40) ? _reg[reg] : 0;
    }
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
            _reg[reg] = value;
        }
        break;
    }
}

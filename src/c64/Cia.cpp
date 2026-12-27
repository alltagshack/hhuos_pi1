#include "c64/Cia.hpp"

Cia::Cia()
    : _outA(0), _outB(0), _ddrA(0), _ddrB(0),
      _ta{0xffff, 0xffff, false, false},
      _tb{0xffff, 0xffff, false, false},
      _controlA(0), _controlB(0), _mask(0), _status(0)
{
}

uint8_t Cia::pins(uint8_t out, uint8_t ddr)
{
    /* An input pin floats high: nothing is pressed, nothing pulls down. */
    return static_cast<uint8_t>((out & ddr) | (~ddr));
}

void Cia::count(Timer& timer, uint8_t bit)
{
    if (!timer.running) {
        return;
    }
    if (timer.counter > 0) {
        --timer.counter;
        return;
    }
    /* Underflow: reload from the latch and signal the interrupt. */
    timer.counter = timer.latch;
    setStatus(bit);
    if (timer.oneShot) {
        timer.running = false;
    }
}

void Cia::tick(unsigned cycles)
{
    for (unsigned i = 0; i < cycles; ++i) {
        count(_ta, 0x01); /* timer A */
        count(_tb, 0x02); /* timer B */
    }
}

uint8_t Cia::read(uint8_t reg)
{
    switch (reg & 0x0f) {
    case 0x00:
        return pins(_outA, _ddrA);
    case 0x01:
        return pins(_outB, _ddrB);
    case 0x02:
        return _ddrA;
    case 0x03:
        return _ddrB;
    case 0x04:
        return static_cast<uint8_t>(_ta.counter & 0xff);
    case 0x05:
        return static_cast<uint8_t>(_ta.counter >> 8);
    case 0x06:
        return static_cast<uint8_t>(_tb.counter & 0xff);
    case 0x07:
        return static_cast<uint8_t>(_tb.counter >> 8);
    case 0x0d: {
        /* Reading acknowledges: the request line drops again. */
        const uint8_t status = _status;
        const uint8_t result = static_cast<uint8_t>(status | (irq() ? 0x80 : 0));
        _status = 0;
        return result;
    }
    case 0x0e:
        return _controlA;
    case 0x0f:
        return _controlB;
    default:
        /* Time of day and the serial shift register are not there yet. */
        return 0;
    }
}

void Cia::write(uint8_t reg, uint8_t value)
{
    switch (reg & 0x0f) {
    case 0x00:
        _outA = value;
        break;
    case 0x01:
        _outB = value;
        break;
    case 0x02:
        _ddrA = value;
        break;
    case 0x03:
        _ddrB = value;
        break;
    case 0x04:
        _ta.latch = static_cast<uint16_t>((_ta.latch & 0xff00) | value);
        break;
    case 0x05:
        /* Writing the high byte loads the counter and starts the timer. */
        _ta.latch = static_cast<uint16_t>((_ta.latch & 0x00ff) | (value << 8));
        _ta.counter = _ta.latch;
        _ta.running = true;
        break;
    case 0x06:
        _tb.latch = static_cast<uint16_t>((_tb.latch & 0xff00) | value);
        break;
    case 0x07:
        _tb.latch = static_cast<uint16_t>((_tb.latch & 0x00ff) | (value << 8));
        _tb.counter = _tb.latch;
        _tb.running = true;
        break;
    case 0x0d:
        /* Bit7 set: enable the named sources, bit7 clear: disable them. */
        if ((value & 0x80) != 0) {
            _mask = static_cast<uint8_t>(_mask | (value & 0x1f));
        } else {
            _mask = static_cast<uint8_t>(_mask & ~(value & 0x1f));
        }
        break;
    case 0x0e:
        if ((value & 0x08) != 0) {
            _ta.counter = _ta.latch; /* force load, the bit clears itself */
        }
        _ta.running = (value & 0x01) != 0;
        _ta.oneShot = (value & 0x10) != 0;
        _controlA = static_cast<uint8_t>(value & ~0x08);
        break;
    case 0x0f:
        if ((value & 0x08) != 0) {
            _tb.counter = _tb.latch;
        }
        _tb.running = (value & 0x01) != 0;
        _tb.oneShot = (value & 0x10) != 0;
        _controlB = static_cast<uint8_t>(value & ~0x08);
        break;
    default:
        /* Time of day and the serial shift register are not there yet. */
        break;
    }
}

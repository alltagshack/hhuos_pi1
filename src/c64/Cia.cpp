#include "c64/Cia.hpp"

Cia::Cia()
    : _outA(0), _outB(0), _ddrA(0), _ddrB(0),
      _keys{0, 0, 0, 0, 0, 0, 0, 0},
      _joyA(0), _joyB(0),
      _ta{0xffff, 0xffff, false, false},
      _tb{0xffff, 0xffff, false, false},
      _controlA(0), _controlB(0), _mask(0), _status(0)
{
}

void Cia::joystick(uint8_t port, uint8_t bits)
{
    bits = static_cast<uint8_t>(bits & 0x1f);
    if (port == 1) {
        _joyB = bits;
    } else if (port == 2) {
        _joyA = bits;
    }
}

void Cia::key(uint8_t row, uint8_t col, bool down)
{
    if (row > 7 || col > 7) {
        return;
    }
    if (down) {
        _keys[row] = static_cast<uint8_t>(_keys[row] | (1u << col));
    } else {
        _keys[row] = static_cast<uint8_t>(_keys[row] & ~(1u << col));
    }
}

uint8_t Cia::pins(uint8_t out, uint8_t ddr)
{
    /* An input pin floats high: nothing is pressed, nothing pulls down. */
    return static_cast<uint8_t>((out & ddr) | (~ddr));
}

void Cia::count(Timer& timer, uint8_t bit, uint8_t& control)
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
        /*
         * One-shot (control bit 3): the timer stops after this
         * interrupt and the start bit clears itself.
         */
        timer.running = false;
        control = static_cast<uint8_t>(control & ~0x01);
    }
}

void Cia::tick(unsigned cycles)
{
    for (unsigned i = 0; i < cycles; ++i) {
        count(_ta, 0x01, _controlA); /* timer A */
        count(_tb, 0x02, _controlB); /* timer B */
    }
}

uint8_t Cia::read(uint8_t reg)
{
    switch (reg & 0x0f) {
    case 0x00:
        /* Control port 2 grounds PA0-4 when a direction is held. */
        return static_cast<uint8_t>(pins(_outA, _ddrA) & ~_joyA);
    case 0x01: {
        /*
         * Keyboard matrix: port A selects a row by driving it low, a
         * pressed key pulls its column down on port B. Only an input
         * pin can be pulled, an output keeps its level. Without a
         * pressed key in a selected row this is the plain port read,
         * so CIA2 (without a matrix) behaves as before.
         *
         * Control port 1 grounds PB0-4 the same way, which the scan
         * sees as pressed columns in every row - the phantom keys of
         * the real machine (see Cia::joystick).
         */
        uint8_t value = static_cast<uint8_t>(pins(_outB, _ddrB) & ~_joyB);
        const uint8_t selected = static_cast<uint8_t>(_ddrA & ~_outA);
        uint8_t pressed = 0;
        for (uint8_t row = 0; row < 8; ++row) {
            if ((selected & (1u << row)) != 0) {
                pressed = static_cast<uint8_t>(pressed | _keys[row]);
            }
        }
        return static_cast<uint8_t>(value & ~(pressed & ~_ddrB));
    }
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
        /*
         * The high byte goes into the latch; a stopped timer takes
         * it into the counter as well, a running one keeps its
         * count. Starting happens with the control register.
         */
        _ta.latch = static_cast<uint16_t>((_ta.latch & 0x00ff) | (value << 8));
        if (!_ta.running) {
            _ta.counter = _ta.latch;
        }
        break;
    case 0x06:
        _tb.latch = static_cast<uint16_t>((_tb.latch & 0xff00) | value);
        break;
    case 0x07:
        _tb.latch = static_cast<uint16_t>((_tb.latch & 0x00ff) | (value << 8));
        if (!_tb.running) {
            _tb.counter = _tb.latch;
        }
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
        /*
         * Bit 4 is the force load strobe (it reads back 0), bit 3
         * the run mode: 1 = one-shot, 0 = continuous. The KERNAL
         * starts its system timer with $11: load the latch, start,
         * and keep running after every underflow.
         */
        if ((value & 0x10) != 0) {
            _ta.counter = _ta.latch;
        }
        _ta.running = (value & 0x01) != 0;
        _ta.oneShot = (value & 0x08) != 0;
        _controlA = static_cast<uint8_t>(value & ~0x10);
        break;
    case 0x0f:
        if ((value & 0x10) != 0) {
            _tb.counter = _tb.latch;
        }
        _tb.running = (value & 0x01) != 0;
        _tb.oneShot = (value & 0x08) != 0;
        _controlB = static_cast<uint8_t>(value & ~0x10);
        break;
    default:
        /* Time of day and the serial shift register are not there yet. */
        break;
    }
}

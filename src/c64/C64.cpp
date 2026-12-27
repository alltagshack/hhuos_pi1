#include "c64/C64.hpp"

#include "devices/PIT.hpp"

C64* C64::_active = nullptr;

C64::C64()
    : _cpu(_mem), _run(true), _qIn(0), _qOut(0), _hold(0), _gap(0)
{
    _active = this;
    _mem.setDevices(&_cia1, &_cia2, &_vic);
}

bool C64::type(char c)
{
    KeyPos key;
    if (!Keymap::find(c, key)) {
        return false; /* the machine has no key for it */
    }
    const uint8_t next = static_cast<uint8_t>((_qIn + 1) & (QLEN - 1));
    if (next == _qOut) {
        return false; /* queue full, the input is faster than the keys */
    }
    _q[_qIn] = key;
    /* the queue entry must be visible before the index moves */
    asm volatile ("" ::: "memory");
    _qIn = next;
    return true;
}

void C64::keyboard()
{
    if (_hold > 0) {
        if (--_hold == 0) {
            _cia1.key(_down.row, _down.col, false);
            if (_down.shift) {
                _cia1.key(LSHIFT_ROW, LSHIFT_COL, false);
            }
            _gap = GAP;
        }
        return;
    }
    if (_gap > 0) {
        --_gap;
        return;
    }
    if (_qIn == _qOut) {
        return;
    }
    /* the index must be read before the entry it points to */
    asm volatile ("" ::: "memory");
    _down = _q[_qOut];
    _qOut = static_cast<uint8_t>((_qOut + 1) & (QLEN - 1));

    _cia1.key(_down.row, _down.col, true);
    if (_down.shift) {
        _cia1.key(LSHIFT_ROW, LSHIFT_COL, true);
    }
    _hold = HOLD;
}

void C64::main()
{
    _cpu.reset();

    while (_run) {
        const unsigned start = PIT::me()->counter();

        keyboard();

        int left = static_cast<int>(FRAME);
        while (left > 0) {
            const unsigned used = _cpu.step();
            _cia1.tick(used);
            _cia2.tick(used);
            _vic.tick(used);
            _cpu.setIrq(_cia1.irq() || _vic.irq());
            _cpu.setNmi(_cia2.irq());
            left -= static_cast<int>(used);
        }

        _screen.render(_mem, _vic, _cia2.portA());

        /* Wait until the frame has taken its 19656 microseconds. */
        while (PIT::me()->counter() - start < FRAME) {
        }
    }
}

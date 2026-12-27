#include "c64/C64.hpp"

#include "devices/PIT.hpp"

C64* C64::_active = nullptr;

C64::C64()
    : _cpu(_mem), _run(true)
{
    _active = this;
    _mem.setDevices(&_cia1, &_cia2, &_vic);
}

void C64::main()
{
    _cpu.reset();

    while (_run) {
        const unsigned start = PIT::me()->counter();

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

#include "c64/Memory.hpp"

#include "c64/Cia.hpp"
#include "c64/Vic.hpp"

/*
 * The ROM images are turned into objects by the Makefile:
 *
 *   objcopy -I binary -O elf32-littlearm roms/<name>.bin roms/<name>.bin.o
 *
 * which wraps the data in _binary_roms_<name>_bin_start/_end.
 */
extern "C" {
extern uint8_t _binary_roms_basic_bin_start[];
extern uint8_t _binary_roms_kernal_bin_start[];
extern uint8_t _binary_roms_chargen_bin_start[];
}

namespace {

const uint8_t* const BASIC = _binary_roms_basic_bin_start;
const uint8_t* const KERNAL = _binary_roms_kernal_bin_start;
const uint8_t* const CHARGEN = _binary_roms_chargen_bin_start;

} // namespace

Memory::Memory()
    : _ddr(0x00), _port(0x00), _dataOut(0x00), _cia1(nullptr), _cia2(nullptr),
      _vic(nullptr), _sidPhase(0), _sidLfsr(0xace1)
{
    for (unsigned i = 0; i < sizeof(_sid); ++i) {
        _sid[i] = 0;
    }
    for (unsigned i = 0; i < sizeof(_ram); ++i) {
        _ram[i] = 0;
    }
    for (unsigned i = 0; i < sizeof(_color); ++i) {
        _color[i] = 0;
    }
    /*
     * The IRQ handler at $FF48 jumps through the user vectors at $0314
     * (IRQ) and $0316 (BRK). The RAM test clears them, so without a
     * default they contain zero and the handler loops forever on the
     * BRK at address 0. Point them at the KERNAL routine $EA31, which
     * is what the stock machine has after reset.
     */
    _ram[0x0314] = 0x31;
    _ram[0x0315] = 0xea;
    _ram[0x0316] = 0x4c;
    _ram[0x0317] = 0xe3;
}

void Memory::setDevices(Cia* cia1, Cia* cia2, Vic* vic)
{
    _cia1 = cia1;
    _cia2 = cia2;
    _vic = vic;
}

uint8_t Memory::portValue() const
{
    /*
     * VICE (c64pla.c c64pla_config_changed) computes the pin levels as
     *   data_read = (data | ~dir) & (data_out | pullup)
     * with pullup = 0x17: an output reads its latch, an input reads the
     * level it last drove (pin capacitance) or the pull-up where one
     * exists.  The cassette sense pull-up therefore makes bit 4 read 1
     * ($01 = $35 with dir = $2f), which is what the cracktro's helper
     * stores at $2e.  Bit 5 reads 0 as input (cassette motor line, no
     * datasette attached - VICE clears it unconditionally on input).
     * tape_sense and caps_sense are 0/1 with no peripherals attached,
     * so VICE's extra clears for those never fire.
     */
    uint8_t v = static_cast<uint8_t>((_port | ~_ddr) & (_dataOut | PULLUPS));
    if ((_ddr & 0x20) == 0) {
        v = static_cast<uint8_t>(v & 0xdf);
    }
    return v;
}

bool Memory::ioVisible() const
{
    /* The I/O area needs CHAREN together with LORAM or HIRAM. */
    const uint8_t p = portValue();
    return (p & 0x04) != 0 && (p & 0x03) != 0;
}

uint8_t Memory::read(uint16_t addr)
{
    /*
     * The 6510 port lives at $0000/$0001: the direction register can
     * be read back at $0000, $0001 reads the pins (an input follows
     * the pull-up, an output its latch). The writes are intercepted in
     * write(), so without this the reads would always see the zeroed
     * RAM underneath and the IRQ handler's "LDA $01" would read 0
     * instead of the mapped configuration - its later "STA $01" then
     * clears HIRAM, the KERNAL ROM vanishes and the CPU fetches BRKs
     * from RAM down to pc=0.
     */
    if (addr == 0x0000) {
        return _ddr;
    }
    if (addr == 0x0001) {
        return portValue();
    }
    if (addr < 0xa000) {
        return _ram[addr];
    }
    if (addr < 0xc000) {
        /*
         * VICE (c64meminit.c) maps BASIC at the configs 3 and 7: LORAM
         * and HIRAM must both be set. Checking LORAM alone keeps the ROM
         * mapped at $A000 while code like the cracktro's decoder runs
         * with RAM there ($01 = $35) and reads its table at $AC09.
         */
        return ((portValue() & 0x03) == 0x03) ? BASIC[addr - 0xa000]
                                               : _ram[addr];
    }
    if (addr < 0xd000) {
        return _ram[addr];
    }
    if (addr < 0xe000) {
        const uint8_t p = portValue();
        const bool roms = (p & 0x03) != 0;      /* LORAM or HIRAM */
        if (!roms) {
            return _ram[addr];
        }
        return (p & 0x04) ? ioRead(addr)        /* CHAREN: I/O */
                          : CHARGEN[addr - 0xd000]; /* !CHAREN: char ROM */
    }
    return (portValue() & 0x02) ? KERNAL[addr - 0xe000] : _ram[addr];
}

void Memory::write(uint16_t addr, uint8_t value)
{
    /* The 6510 port decides how the PLA maps the ROMs and the I/O. */
    if (addr == 0x0000) {
        _ddr = value;
        _dataOut = static_cast<uint8_t>((_dataOut & ~_ddr) | (_port & _ddr));
        return;
    }
    if (addr == 0x0001) {
        _port = value;
        _dataOut = static_cast<uint8_t>((_dataOut & ~_ddr) | (_port & _ddr));
        return;
    }

    if (addr >= 0xd000 && addr < 0xe000 && ioVisible()) {
        ioWrite(addr, value);
        return;
    }
    /*
     * The sprite data pointers live at screen matrix base + $3F8 of
     * the current VIC bank (VICE: ((regs[0x18] & 0xf0) << 6) + 0x3f8),
     * which is $07F8-$07FF only for a matrix at $0400.  Games that
     * multiplex sprites swap them mid-frame, so the renderer needs the
     * write with its raster line too.
     */
    if (_vic != nullptr) {
        const uint16_t base = static_cast<uint16_t>(
            ((_vic->reg(0x18) & 0xf0) << 6) + 0x3f8);
        const uint16_t off = static_cast<uint16_t>(addr & 0x3fff);
        if (off >= base && off <= base + 7) {
            _vic->noteWrite(static_cast<uint8_t>(0x40 + (off - base)),
                value, _ram[addr]);
        }
    }
    /* Everything else is RAM, also underneath a mapped ROM. */
    _ram[addr] = value;
}

uint8_t Memory::vicRead(uint16_t addr)
{
    /*
     * The VIC sees the character ROM when the fetch address matches
     * the chargen window.  VICE programs this as mask/value
     * (c64mem.c: vicii_set_chargen_addr_options(0x7000, 0x1000)),
     * i.e. only $1000-$1FFF (bank 0) and $9000-$9FFF (bank 2) map to
     * the ROM; $5000-$5FFF (bank 1) and $D000-$DFFF (bank 3) stay in
     * RAM.  Screen matrix, character and sprite fetches all go through
     * this test, and because the matrix is $0400-aligned and at most
     * 1000 bytes long (and a sprite fetch 64 bytes), no fetch can
     * straddle a window boundary - deciding per byte is therefore
     * identical to VICE's decision on the fetch base address.
     */
    if ((addr & 0x7000) == 0x1000) {
        return CHARGEN[addr & 0x0fff];
    }
    return _ram[addr];
}

uint8_t Memory::ioRead(uint16_t addr)
{
    if (addr < 0xd800) {
        if (_vic != nullptr && addr < 0xd400) {
            return _vic->read(static_cast<uint8_t>(addr - 0xd000));
        }
        if (addr < 0xd420) {
            /*
             * Voice 3: the noise is what many games read as their
             * random source ($D41B/$D41C), the other SID registers
             * are write only on the real chip.
             */
            if ((addr & 0x1f) >= 0x1b) {
                return static_cast<uint8_t>(_sidLfsr >> 8);
            }
            return 0;
        }
        return 0; /* the open I/O area */
    }
    if (addr < 0xdc00) {
        return _color[addr - 0xd800];
    }
    if (addr < 0xdd00) {
        return (_cia1 != nullptr)
            ? _cia1->read(static_cast<uint8_t>(addr - 0xdc00)) : 0;
    }
    if (addr < 0xde00) {
        return (_cia2 != nullptr)
            ? _cia2->read(static_cast<uint8_t>(addr - 0xdd00)) : 0;
    }
    return 0;
}

void Memory::ioWrite(uint16_t addr, uint8_t value)
{
    if (addr < 0xd800) {
        if (_vic != nullptr && addr < 0xd400) {
            _vic->write(static_cast<uint8_t>(addr - 0xd000), value);
        } else if (addr < 0xd420) {
            _sid[addr - 0xd400] = value;
        }
        return; /* the open I/O area ignores writes */
    }
    if (addr < 0xdc00) {
        _color[addr - 0xd800] = value;
        return;
    }
    if (addr < 0xdd00) {
        if (_cia1 != nullptr) {
            _cia1->write(static_cast<uint8_t>(addr - 0xdc00), value);
        }
        return;
    }
    if (addr < 0xde00) {
        if (_cia2 != nullptr) {
            _cia2->write(static_cast<uint8_t>(addr - 0xdd00), value);
        }
    }
}

void Memory::sidTick(unsigned cycles)
{
    /*
     * Voice 3 adds its 16 bit frequency to the phase every PHI2 cycle,
     * every wrap of the phase shifts the noise register once. The
     * chip uses a 23 bit shift register, 16 bits give the same kind
     * of value for the random reads. With the frequency zero the
     * voice does not run and the noise stays - like on the real
     * hardware, where an untouched voice keeps its output.
     */
    const unsigned freq = static_cast<unsigned>(_sid[0x0e])
                        | (static_cast<unsigned>(_sid[0x0f]) << 8);
    if (freq == 0) {
        return;
    }
    _sidPhase += freq * cycles;
    while (_sidPhase >= 0x10000) {
        _sidPhase -= 0x10000;
        const uint16_t lfsr = _sidLfsr;
        const uint16_t bit = static_cast<uint16_t>(
            ((lfsr >> 15) ^ (lfsr >> 13) ^ (lfsr >> 12) ^ (lfsr >> 10)) & 1);
        _sidLfsr = static_cast<uint16_t>((lfsr << 1) | bit);
        if (_sidLfsr == 0) {
            _sidLfsr = 0xace1; /* the register must never stall */
        }
    }
}

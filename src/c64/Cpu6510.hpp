#pragma once

#include <stdint.h>

#include "c64/Memory.hpp"

/*
 * MOS 6510: a 6502 core with an integrated I/O port. The port lives in
 * the Memory (addresses $00 and $01), everything else is the classic
 * CPU: registers,13 addressing modes, all official opcodes and the
 * cycle count of each of them.
 */
class Cpu6510 {
public:
    explicit Cpu6510(Memory& mem);

    /// Load PC from the reset vector and set the power on state.
    void reset();

    /**
     * Take a pending interrupt or execute one instruction.
     * @return the consumed phi2 cycles.
     */
    unsigned step();

    /// Level of the IRQ line (CIA1 and the raster interrupt).
    void setIrq(bool on) { _irq = on; }

    /// Edge of the NMI line (CIA2), only a rising edge is taken.
    void setNmi(bool on);

    /// Current program counter (for debugging).
    uint16_t pc() const { return _pc; }

    /// Stack pointer (for debugging).
    uint8_t sp() const { return _sp; }

    /// Registers and status flags (for debugging).
    uint8_t a() const { return _a; }
    uint8_t x() const { return _x; }
    uint8_t y() const { return _y; }
    uint8_t p() const { return _p; }

private:
    enum Flag : uint8_t {
        C = 0x01, Z = 0x02, I = 0x04, D = 0x08,
        B = 0x10, U = 0x20, V = 0x40, N = 0x80
    };

    uint8_t rd(uint16_t addr) { return _mem.read(addr); }
    void wr(uint16_t addr, uint8_t value) { _mem.write(addr, value); }

    uint8_t fetch();
    uint16_t fetch16();
    uint16_t read16(uint16_t addr);
    /// Zero page indirect with wrap around, used by (zp,X) and (zp),Y.
    uint16_t read16z(uint8_t zp);

    void push(uint8_t value);
    uint8_t pop();

    /// Effective address of a mode; sets _crossed on a page boundary.
    uint16_t ea(uint8_t mode);
    uint16_t index(uint16_t base, uint8_t idx);

    /// Branch condition of a branch opcode.
    bool branchTaken(uint8_t op) const;

    /// The indexed read crossed a page: one cycle more.
    void pagePenalty() { if (_crossed) { ++_cycles; } }

    void interrupt(uint16_t vector, bool brk);
    void setFlag(uint8_t flag, bool on);
    void nz(uint8_t value);

    void adc(uint8_t value);
    void sbc(uint8_t value);
    void cmp(uint8_t reg, uint8_t value);
    void asl(uint8_t& v);
    void lsr(uint8_t& v);
    void rol(uint8_t& v);
    void ror(uint8_t& v);

    Memory& _mem;

    uint8_t _a;
    uint8_t _x;
    uint8_t _y;
    uint8_t _sp;
    uint8_t _p;
    uint16_t _pc;

    bool _irq;
    bool _nmiLevel;
    bool _nmiPending;

    /// Cycles of the instruction that is currently executed.
    unsigned _cycles;
    /// The effective address crossed a page (extra cycle for reads).
    bool _crossed;
};

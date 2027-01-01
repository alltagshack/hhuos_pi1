#pragma once

#include <stdint.h>

/*
 * Opcode table of the 6502/6510, shared by the CPU core and by the
 * disassembler (Dis6502). The disassembler has to step through memory
 * exactly like the CPU does, so both work from one description of the
 * 256 opcodes instead of two that could drift apart.
 *
 * The addressing modes are the ones of the emulator: the
 * undocumented opcodes that real programs execute (LAX, SAX, SLO,
 * RLA, SRE, RRA, DCP, ISC, the immediate combinations and the
 * operand swallowing NOPs) carry their real mode and cycle count,
 * the few nobody uses stay implied NOPs with two cycles.
 */

enum : uint8_t {
    M_IMP, M_ACC, M_IMM, M_ZP, M_ZPX, M_ZPY,
    M_ABS, M_ABX, M_ABY, M_IND, M_IZX, M_IZY, M_REL
};

struct Op {
    uint8_t mode;
    uint8_t cycles;
};

/*
 * Mode and base cycles of all 256 opcodes. The count is the one
 * without the page crossing penalty, which is added while the
 * effective address of a read is calculated.
 */
extern const Op OPS[256];

/*
 * Mnemonic of every opcode, "???" for the unused ones. It lives next
 * to OPS so that the disassembler and the CPU can never disagree
 * about what an instruction is.
 */
extern const char* const OPNAMES[256];

/// Number of bytes an instruction with this addressing mode occupies.
inline unsigned opLength(uint8_t mode)
{
    switch (mode) {
    case M_IMP:
    case M_ACC:
        return 1;
    case M_ABS:
    case M_ABX:
    case M_ABY:
    case M_IND:
        return 3;
    default:
        return 2;
    }
}

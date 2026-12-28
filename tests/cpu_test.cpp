/*
 * Host side execution test for the 6510 core (src/c64/Cpu6510.cpp),
 * compiled with the system compiler instead of the cross toolchain.
 *
 * Run with "make test". Three parts:
 *
 *  - instructions: small programs in RAM, checked against the
 *    registers, flags, memory and cycle counts a real 6502 produces.
 *    Every program starts in the reset state Cpu6510::reset() gives
 *    (A=X=Y=0, SP=$FD, P=$24).
 *  - switch: every official opcode has a case label in Cpu6510.cpp,
 *    which is the check that would have caught the missing CPX/CPY
 *    executions.
 *  - boot: the real KERNAL and BASIC images run until the screen has
 *    been cleared and the BASIC banner with READY. is on it. Then a
 *    command is typed through the keyboard matrix and the answer has
 *    to appear on the screen. Skipped with a note when roms/ does
 *    not contain the images.
 *  - keymap: every character of the serial input is checked against
 *    the keyboard decode tables of the real KERNAL, so the binding
 *    table in src/c64/Keymap.cpp cannot drift away from the ROM.
 *
 * The Makefile links the ROM images into the kernel as
 * _binary_roms_*_bin_start; the same symbols are defined here as
 * arrays that are filled from roms/. Zeroed arrays are enough for the
 * instruction tests, only the boot test needs the real images.
 */
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "c64/Cia.hpp"
#include "c64/Cpu6510.hpp"
#include "c64/Keymap.hpp"
#include "c64/Memory.hpp"
#include "c64/Opcodes.hpp"
#include "c64/Vic.hpp"

extern "C" {
uint8_t _binary_roms_basic_bin_start[8192];
uint8_t _binary_roms_kernal_bin_start[8192];
uint8_t _binary_roms_chargen_bin_start[4096];
}

namespace {

int checks = 0;
int failures = 0;
const char* cur = ""; ///< Name of the running case, printed by check().

void check(bool cond, const char* fmt, ...)
{
    ++checks;
    if (cond) {
        return;
    }
    ++failures;
    std::printf("FAIL: %s: ", cur);
    va_list ap;
    va_start(ap, fmt);
    std::vprintf(fmt, ap);
    va_end(ap);
    std::printf("\n");
}

void expectU(unsigned got, unsigned want, const char* what)
{
    check(got == want, "%s = %02x, want %02x", what, got, want);
}

/* ---------------------------------------------------------------- */
/* Machine under test                                                */
/* ---------------------------------------------------------------- */

Cia cia1;
Cia cia2;
Vic vic;
Memory mem;
Cpu6510 cpu(mem);

const uint16_t PROG = 0xc000; ///< Programs live in flat RAM.

/// The last instructions before a stop, for the failure report.
const unsigned HIST = 32;
struct Hist {
    uint16_t pc;
    uint8_t op;
};
Hist hist[HIST];
unsigned histHead = 0;
unsigned histLen = 0;

void histReset()
{
    histHead = 0;
    histLen = 0;
}

void histAdd(uint16_t pc, uint8_t op)
{
    hist[histHead].pc = pc;
    hist[histHead].op = op;
    histHead = (histHead + 1) % HIST;
    if (histLen < HIST) {
        ++histLen;
    }
}

void histPrint()
{
    for (unsigned i = 0; i < histLen; ++i) {
        const Hist& h = hist[(histHead + HIST - histLen + i) % HIST];
        std::printf("       %04x: %02x\n", h.pc, h.op);
    }
}

/// Points a KERNAL ROM vector ($fffa, $fffc or $fffe) at a target.
void setVector(uint16_t vec, uint16_t target)
{
    const unsigned off = static_cast<unsigned>(vec - 0xe000);
    _binary_roms_kernal_bin_start[off] = static_cast<uint8_t>(target);
    _binary_roms_kernal_bin_start[off + 1] =
        static_cast<uint8_t>(target >> 8);
}

/// Writes the program, points the reset vector at it, resets the CPU.
void begin(uint16_t addr, const uint8_t* code, unsigned len)
{
    for (unsigned i = 0; i < len; ++i) {
        mem.write(static_cast<uint16_t>(addr + i), code[i]);
    }
    setVector(0xfffc, addr);
    cpu.reset();
    histReset();
}

struct Run {
    bool ended;     ///< pc reached the expected end
    bool crashed;   ///< pc ran into page 0
    bool exhausted; ///< instruction budget used up
    unsigned steps;
    unsigned cycles;
};

/*
 * Steps until endPc, until the pc runs into page 0 (no healthy
 * program does, it is where the zero page and the stack live) or
 * until the budget runs out. The history ring records what the CPU
 * looked at, so a failure shows the way to the crash.
 */
Run run(uint16_t endPc, unsigned budget = 100000)
{
    Run r = { false, false, false, 0, 0 };
    while (true) {
        const uint16_t pc = cpu.pc();
        if (pc == endPc) {
            r.ended = true;
            break;
        }
        if (pc < 0x0200) {
            r.crashed = true;
            break;
        }
        if (r.steps >= budget) {
            r.exhausted = true;
            break;
        }
        histAdd(pc, mem.read(pc));
        r.cycles += cpu.step();
        ++r.steps;
    }
    return r;
}

/// True when the program stopped at endPc; reports where it went else.
bool reached(const Run& r, uint16_t endPc)
{
    if (r.crashed) {
        check(false, "crashed into page 0 at pc=%04x", cpu.pc());
        histPrint();
        return false;
    }
    if (r.exhausted) {
        check(false, "did not reach %04x, stopped at %04x", endPc, cpu.pc());
        histPrint();
        return false;
    }
    return true;
}

/* ---------------------------------------------------------------- */
/* Instruction cases                                                 */
/* ---------------------------------------------------------------- */

struct Poke {
    uint16_t addr; ///< 0 = slot unused
    uint8_t val;
};

/*
 * One row: name, length, code, expected steps and cycles, then the
 * optional end address, start address, registers (a x y p sp), the
 * bytes written before the run and the bytes verified after it.
 * Everything with a default keeps it: end = addr + len, addr = $C000,
 * registers = the reset state, no pokes, no checks. p = 0xff skips
 * the flag check, which the decimal ADC needs: on the NMOS chip N and
 * Z come from the binary intermediate result, not from the BCD one,
 * and the boot test tells whether BASIC depends on it.
 */
struct Case {
    const char* name;
    uint8_t len;
    uint8_t code[16];
    unsigned steps;
    unsigned cycles;
    uint16_t end = 0;
    uint16_t addr = PROG;
    uint8_t a = 0;
    uint8_t x = 0;
    uint8_t y = 0;
    uint8_t p = 0x24;
    uint8_t sp = 0xfd;
    Poke poke[4] = {};
    Poke check[2] = {};
    uint16_t irqVec = 0; ///< 0 keeps the ROM vector at $fffe
};

const Case CASES[] = {
    /* --- loads -------------------------------------------------- */
    { "LDA #$42",        2, { 0xa9, 0x42 }, 1, 2, 0, PROG, 0x42 },
    { "LDA #$00 sets Z", 2, { 0xa9, 0x00 }, 1, 2, 0, PROG, 0, 0, 0, 0x26 },
    { "LDA #$80 sets N", 2, { 0xa9, 0x80 }, 1, 2, 0, PROG, 0x80, 0, 0, 0xa4 },
    { "LDA $10",         2, { 0xa5, 0x10 }, 1, 3, 0, PROG, 0x77,
      0, 0, 0x24, 0xfd, { { 0x0010, 0x77 } } },
    { "LDA $0e,X",       4, { 0xa2, 0x02, 0xb5, 0x0e }, 2, 6, 0, PROG,
      0x5a, 2, 0, 0x24, 0xfd, { { 0x0010, 0x5a } } },
    { "LDX $0f,Y",       4, { 0xa0, 0x01, 0xb6, 0x0f }, 2, 6, 0, PROG,
      0, 0x33, 1, 0x24, 0xfd, { { 0x0010, 0x33 } } },
    { "LDA $0400",       3, { 0xad, 0x00, 0x04 }, 1, 4, 0, PROG, 0x5a,
      0, 0, 0x24, 0xfd, { { 0x0400, 0x5a } } },
    { "LDA $03fd,X",     5, { 0xa2, 0x02, 0xbd, 0xfd, 0x03 }, 2, 6, 0,
      PROG, 0x11, 2, 0, 0x24, 0xfd, { { 0x03ff, 0x11 } } },
    { "LDA $03ff,X page", 5, { 0xa2, 0x02, 0xbd, 0xff, 0x03 }, 2, 7, 0,
      PROG, 0x22, 2, 0, 0x24, 0xfd, { { 0x0401, 0x22 } } },
    { "LDA $0400,Y",     5, { 0xa0, 0x01, 0xb9, 0x00, 0x04 }, 2, 6, 0,
      PROG, 0x33, 0, 1, 0x24, 0xfd, { { 0x0401, 0x33 } } },
    { "LDA ($1c,X)",     4, { 0xa2, 0x04, 0xa1, 0x1c }, 2, 8, 0, PROG,
      0x66, 4, 0, 0x24, 0xfd,
      { { 0x0020, 0x00 }, { 0x0021, 0x05 }, { 0x0500, 0x66 } } },
    { "LDA ($22),Y",     4, { 0xa0, 0x02, 0xb1, 0x22 }, 2, 7, 0, PROG,
      0x77, 0, 2, 0x24, 0xfd,
      { { 0x0022, 0x00 }, { 0x0023, 0x05 }, { 0x0502, 0x77 } } },

    /* --- stores ------------------------------------------------- */
    { "STA $10",         4, { 0xa9, 0x42, 0x85, 0x10 }, 2, 5, 0, PROG,
      0x42, 0, 0, 0x24, 0xfd, {}, { { 0x0010, 0x42 } } },
    { "STA $1234",       5, { 0xa9, 0x42, 0x8d, 0x34, 0x12 }, 2, 6, 0,
      PROG, 0x42, 0, 0, 0x24, 0xfd, {}, { { 0x1234, 0x42 } } },
    { "STA $0400,X",     7, { 0xa2, 0x04, 0xa9, 0x99, 0x9d, 0x00, 0x04 },
      3, 9, 0, PROG, 0x99, 4, 0, 0xa4, 0xfd, {}, { { 0x0404, 0x99 } } },
    { "STA $0400,Y",     7, { 0xa0, 0x02, 0xa9, 0x99, 0x99, 0x00, 0x04 },
      3, 9, 0, PROG, 0x99, 0, 2, 0xa4, 0xfd, {}, { { 0x0402, 0x99 } } },
    { "STA ($20),Y",     6, { 0xa0, 0x02, 0xa9, 0x77, 0x91, 0x20 }, 3, 10,
      0, PROG, 0x77, 0, 2, 0x24, 0xfd,
      { { 0x0020, 0x00 }, { 0x0021, 0x04 } }, { { 0x0402, 0x77 } } },
    { "STA ($20,X)",     6, { 0xa2, 0x04, 0xa9, 0x77, 0x81, 0x20 }, 3, 10,
      0, PROG, 0x77, 4, 0, 0x24, 0xfd,
      { { 0x0024, 0x00 }, { 0x0025, 0x05 } }, { { 0x0500, 0x77 } } },
    { "STX/STY $10/$11", 8,
      { 0xa2, 0x05, 0xa0, 0x07, 0x86, 0x10, 0x84, 0x11 }, 4, 10, 0, PROG,
      0, 5, 7, 0x24, 0xfd, {}, { { 0x0010, 0x05 }, { 0x0011, 0x07 } } },

    /* --- compares (the CPX/CPY regression) ---------------------- */
    { "CPX #$10 equal",  4, { 0xa2, 0x10, 0xe0, 0x10 }, 2, 4, 0, PROG,
      0, 0x10, 0, 0x27 },
    { "CPX #$20 less",   4, { 0xa2, 0x10, 0xe0, 0x20 }, 2, 4, 0, PROG,
      0, 0x10, 0, 0xa4 },
    { "CPX #$08 greater", 4, { 0xa2, 0x10, 0xe0, 0x08 }, 2, 4, 0, PROG,
      0, 0x10, 0, 0x25 },
    { "CPY #$05 equal",  4, { 0xa0, 0x05, 0xc0, 0x05 }, 2, 4, 0, PROG,
      0, 0, 5, 0x27 },
    { "CPY #$10 less",   4, { 0xa0, 0x00, 0xc0, 0x10 }, 2, 4, 0, PROG,
      0, 0, 0, 0xa4 },
    { "CPX $10",         4, { 0xa2, 0x10, 0xe4, 0x10 }, 2, 5, 0, PROG,
      0, 0x10, 0, 0x27, 0xfd, { { 0x0010, 0x10 } } },
    { "CPX $0400",       5, { 0xa2, 0x10, 0xec, 0x00, 0x04 }, 2, 6, 0,
      PROG, 0, 0x10, 0, 0x27, 0xfd, { { 0x0400, 0x10 } } },
    { "CPY $10",         4, { 0xa0, 0x05, 0xc4, 0x10 }, 2, 5, 0, PROG,
      0, 0, 5, 0x27, 0xfd, { { 0x0010, 0x05 } } },
    { "CPY $0400",       5, { 0xa0, 0x05, 0xcc, 0x00, 0x04 }, 2, 6, 0,
      PROG, 0, 0, 5, 0x27, 0xfd, { { 0x0400, 0x05 } } },

    /* --- arithmetic --------------------------------------------- */
    { "CMP #$42 equal",  4, { 0xa9, 0x42, 0xc9, 0x42 }, 2, 4, 0, PROG,
      0x42, 0, 0, 0x27 },
    { "CMP #$50 less",   4, { 0xa9, 0x42, 0xc9, 0x50 }, 2, 4, 0, PROG,
      0x42, 0, 0, 0xa4 },
    { "ADC #$01 over",   5, { 0x18, 0xa9, 0x7f, 0x69, 0x01 }, 3, 6, 0,
      PROG, 0x80, 0, 0, 0xe4 },
    { "ADC #$01 carry",  5, { 0x18, 0xa9, 0xff, 0x69, 0x01 }, 3, 6, 0,
      PROG, 0x00, 0, 0, 0x27 },
    { "ADC carry in",    5, { 0x38, 0xa9, 0x00, 0x69, 0x00 }, 3, 6, 0,
      PROG, 0x01, 0, 0, 0x24 },
    { "SBC #$20 borrow", 5, { 0x38, 0xa9, 0x10, 0xe9, 0x20 }, 3, 6, 0,
      PROG, 0xf0, 0, 0, 0xa4 },
    { "SBC #$50 zero",   5, { 0x38, 0xa9, 0x50, 0xe9, 0x50 }, 3, 6, 0,
      PROG, 0x00, 0, 0, 0x27 },
    { "SBC borrow in",   5, { 0x18, 0xa9, 0x10, 0xe9, 0x0f }, 3, 6, 0,
      PROG, 0x00, 0, 0, 0x27 },

    /* --- shifts -------------------------------------------------- */
    { "ASL A",           3, { 0xa9, 0x81, 0x0a }, 2, 4, 0, PROG, 0x02,
      0, 0, 0x25 },
    { "LSR A",           3, { 0xa9, 0x01, 0x4a }, 2, 4, 0, PROG, 0x00,
      0, 0, 0x27 },
    { "ROL A carry in",  4, { 0x38, 0xa9, 0x80, 0x2a }, 3, 6, 0, PROG,
      0x01, 0, 0, 0x25 },
    { "ROR A carry in",  4, { 0x38, 0xa9, 0x01, 0x6a }, 3, 6, 0, PROG,
      0x80, 0, 0, 0xa5 },
    { "ASL $10",         2, { 0x06, 0x10 }, 1, 5, 0, PROG, 0, 0, 0, 0x25,
      0xfd, { { 0x0010, 0x81 } }, { { 0x0010, 0x02 } } },
    { "LSR $10",         2, { 0x46, 0x10 }, 1, 5, 0, PROG, 0, 0, 0, 0x27,
      0xfd, { { 0x0010, 0x01 } }, { { 0x0010, 0x00 } } },
    { "ROL $10",         3, { 0x38, 0x26, 0x10 }, 2, 7, 0, PROG, 0, 0, 0,
      0x25, 0xfd, { { 0x0010, 0x80 } }, { { 0x0010, 0x01 } } },
    { "ROR $10",         3, { 0x38, 0x66, 0x10 }, 2, 7, 0, PROG, 0, 0, 0,
      0xa5, 0xfd, { { 0x0010, 0x01 } }, { { 0x0010, 0x80 } } },
    { "INC $10",         2, { 0xe6, 0x10 }, 1, 5, 0, PROG, 0, 0, 0, 0xa4,
      0xfd, { { 0x0010, 0x7f } }, { { 0x0010, 0x80 } } },
    { "DEC $10",         2, { 0xc6, 0x10 }, 1, 5, 0, PROG, 0, 0, 0, 0x26,
      0xfd, { { 0x0010, 0x01 } }, { { 0x0010, 0x00 } } },
    { "INC $0400,X",     5, { 0xa2, 0x05, 0xfe, 0x00, 0x04 }, 2, 9, 0,
      PROG, 0, 5, 0, 0x26, 0xfd, { { 0x0405, 0xff } },
      { { 0x0405, 0x00 } } },

    /* --- registers ---------------------------------------------- */
    { "INX/DEY wrap",    6, { 0xa2, 0xff, 0xe8, 0xa0, 0x00, 0x88 }, 4, 8,
      0, PROG, 0, 0, 0xff, 0xa4 },
    { "TAX/TAY/TSX",     5, { 0xa9, 0x80, 0xaa, 0xa8, 0xba }, 4, 8, 0,
      PROG, 0x80, 0xfd, 0x80, 0xa4 },
    { "TXA/TYA",         6, { 0xa2, 0x42, 0x8a, 0xa0, 0x7f, 0x98 }, 4, 8,
      0, PROG, 0x7f, 0x42, 0x7f, 0x24 },
    { "TXS",             3, { 0xa2, 0x7f, 0x9a }, 2, 4, 0, PROG, 0, 0x7f,
      0, 0x24, 0x7f },
    { "TSX",             1, { 0xba }, 1, 2, 0, PROG, 0, 0xfd, 0, 0xa4 },

    /* --- stack --------------------------------------------------- */
    { "PHA/PLA",         6, { 0xa9, 0x42, 0x48, 0xa9, 0x00, 0x68 }, 4, 11,
      0, PROG, 0x42, 0, 0, 0x24 },
    { "PHP/PLP",         4, { 0x38, 0x08, 0x18, 0x28 }, 4, 11, 0, PROG,
      0, 0, 0, 0x25 },

    /* --- control -------------------------------------------------- */
    { "JMP $c010",       3, { 0x4c, 0x10, 0xc0 }, 1, 3, 0xc010 },
    { "JMP ($30ff) wrap", 3, { 0x6c, 0xff, 0x30 }, 1, 5, 0x1234, PROG,
      0, 0, 0, 0x24, 0xfd,
      { { 0x30ff, 0x34 }, { 0x3000, 0x12 }, { 0x3100, 0x56 } } },
    { "JSR/RTS",        10,
      { 0x20, 0x07, 0xc0, 0xa9, 0x42, 0xea, 0xea, 0xa2, 0x99, 0x60 },
      4, 16, 0xc005, PROG, 0x42, 0x99 },
    { "BRK",             8,
      { 0xa9, 0x42, 0x00, 0xff, 0xea, 0xea, 0xa2, 0x99 }, 3, 11, 0xc008,
      PROG, 0x42, 0x99, 0, 0xa4, 0xfa, {}, { { 0x01fc, 0x04 },
      { 0x01fb, 0x34 } }, 0xc006 },
    { "RTI",             1, { 0x40 }, 1, 6, 0xc034, PROG, 0, 0, 0, 0x25,
      0x00, { { 0x01fe, 0x25 }, { 0x01ff, 0x34 }, { 0x0100, 0xc0 } } },

    /* --- branches -------------------------------------------------- */
    { "BNE not taken",   4, { 0xa9, 0x00, 0xd0, 0x02 }, 2, 4, 0, PROG,
      0, 0, 0, 0x26 },
    { "BEQ taken",       4, { 0xa9, 0x00, 0xf0, 0x02 }, 2, 5, 0xc006,
      PROG, 0, 0, 0, 0x26 },
    { "BNE backward",    8,
      { 0xe6, 0x10, 0xa5, 0x10, 0xc9, 0x02, 0xd0, 0xf8 }, 8, 25, 0, PROG,
      2, 0, 0, 0x27, 0xfd, { { 0x0010, 0x00 } }, { { 0x0010, 0x02 } } },
    { "BEQ page cross",  4, { 0xa9, 0x00, 0xf0, 0xfb }, 2, 6, 0xbfff,
      PROG, 0, 0, 0, 0x26 },

    /* --- flags and the unused opcodes ------------------------------ */
    { "SEC SED",         2, { 0x38, 0xf8 }, 2, 4, 0, PROG, 0, 0, 0, 0x2d },
    { "CLI",             1, { 0x58 }, 1, 2, 0, PROG, 0, 0, 0, 0x20 },
    { "CLI SEI",         2, { 0x58, 0x78 }, 2, 4, 0, PROG, 0, 0, 0, 0x24 },
    { "SED CLD SEC CLC", 4, { 0xf8, 0xd8, 0x38, 0x18 }, 4, 8, 0, PROG,
      0, 0, 0, 0x24 },
    { "BIT $10",         4, { 0xa9, 0x3f, 0x24, 0x10 }, 2, 5, 0, PROG,
      0x3f, 0, 0, 0xe6, 0xfd, { { 0x0010, 0xc0 } } },
    { "unused $02",      1, { 0x02 }, 1, 2 },

    /* --- decimal mode --------------------------------------------- */
    { "SED ADC 09+01",   6, { 0xf8, 0x18, 0xa9, 0x09, 0x69, 0x01 }, 4, 8,
      0, PROG, 0x10, 0, 0, 0x2c },
    { "SED ADC 99+01",   6, { 0xf8, 0x38, 0xa9, 0x99, 0x69, 0x01 }, 4, 8,
      0, PROG, 0x01, 0, 0, 0xff },
    { "SED SBC 10-01",   6, { 0xf8, 0x38, 0xa9, 0x10, 0xe9, 0x01 }, 4, 8,
      0, PROG, 0x09, 0, 0, 0x2d },
};

void runCase(const Case& c)
{
    cur = c.name;
    const uint16_t end = c.end != 0
        ? c.end : static_cast<uint16_t>(c.addr + c.len);

    begin(c.addr, c.code, c.len);
    if (c.irqVec != 0) {
        setVector(0xfffe, c.irqVec);
    }
    for (const Poke& p : c.poke) {
        if (p.addr != 0) {
            mem.write(p.addr, p.val);
        }
    }

    const Run r = run(end);
    if (!reached(r, end)) {
        return;
    }

    expectU(r.steps, c.steps, "steps");
    expectU(r.cycles, c.cycles, "cycles");
    if (c.p != 0xff) {
        expectU(cpu.p(), c.p, "p");
    }
    expectU(cpu.a(), c.a, "a");
    expectU(cpu.x(), c.x, "x");
    expectU(cpu.y(), c.y, "y");
    expectU(cpu.sp(), c.sp, "sp");
    for (const Poke& p : c.check) {
        if (p.addr != 0) {
            const uint8_t got = mem.read(p.addr);
            check(got == p.val, "[$%04x] = %02x, want %02x",
                p.addr, got, p.val);
        }
    }
}

/* ---------------------------------------------------------------- */
/* IRQ and NMI                                                       */
/* ---------------------------------------------------------------- */

void testIrq()
{
    cur = "IRQ";
    static const uint8_t code[] = { 0x58, 0xea }; // CLI, NOP
    begin(PROG, code, sizeof(code));
    setVector(0xfffe, 0xc010);
    cpu.setIrq(true);

    // I is set after reset, so the first step has to execute CLI.
    unsigned cycles = cpu.step();
    check(cycles == 2, "step with I set took %u cycles, want 2", cycles);
    check(cpu.pc() == PROG + 1, "pc after CLI = %04x, want %04x",
        cpu.pc(), PROG + 1);

    // I is clear now, the pending IRQ comes before the NOP.
    cycles = cpu.step();
    check(cycles == 7, "IRQ response took %u cycles, want 7", cycles);
    check(cpu.pc() == 0xc010, "IRQ jumped to %04x, want c010", cpu.pc());
    cpu.setIrq(false);
}

void testNmi()
{
    cur = "NMI";
    static const uint8_t code[] = { 0xea }; // NOP
    begin(PROG, code, sizeof(code));
    setVector(0xfffa, 0xc020);
    cpu.setNmi(true);

    const unsigned cycles = cpu.step();
    check(cycles == 7, "NMI response took %u cycles, want 7", cycles);
    check(cpu.pc() == 0xc020, "NMI jumped to %04x, want c020",
        cpu.pc());
    cpu.setNmi(false);
}

/* ---------------------------------------------------------------- */
/* Switch coverage                                                   */
/* ---------------------------------------------------------------- */

/*
 * Every official opcode has to be handled in Cpu6510.cpp: a case
 * label in step() or, for the branches, one in branchTaken(). BEQ
 * ($f0) has no label at all, it is the default of branchTaken(), so
 * it is exempted here. This is the check that would have caught the
 * missing CPX/CPY executions before the BASIC cold start looped
 * forever.
 */
void runSwitchCoverage()
{
    cur = "switch coverage";
    std::FILE* f = std::fopen("src/c64/Cpu6510.cpp", "r");
    if (f == nullptr) {
        std::printf("SKIP: src/c64/Cpu6510.cpp not readable, "
                    "switch coverage not checked\n");
        return;
    }

    bool seen[256];
    std::memset(seen, 0, sizeof(seen));
    char line[512];
    while (std::fgets(line, sizeof(line), f) != nullptr) {
        const char* p = line;
        while ((p = std::strstr(p, "case ")) != nullptr) {
            p += 5;
            if (p[0] == '0' && p[1] == 'x') {
                char* end = nullptr;
                const unsigned long v = std::strtoul(p + 2, &end, 16);
                if (end != p + 2 && v < 256) {
                    seen[v] = true;
                }
            }
        }
    }
    std::fclose(f);

    seen[0xf0] = true; // BEQ is the default of branchTaken()

    for (int op = 0; op < 256; ++op) {
        if (OPNAMES[op] == nullptr || OPNAMES[op][0] == '?') {
            continue; // unused opcode, executes as a NOP
        }
        ++checks;
        if (!seen[op]) {
            ++failures;
            std::printf("FAIL: opcode %02x (%s) has no case in "
                        "Cpu6510.cpp\n", op, OPNAMES[op]);
        }
    }
}

/* ---------------------------------------------------------------- */
/* Boot                                                              */
/* ---------------------------------------------------------------- */

bool loadRomFile(const char* path, uint8_t* dst, unsigned size)
{
    std::FILE* f = std::fopen(path, "rb");
    if (f == nullptr) {
        return false;
    }
    const unsigned n = static_cast<unsigned>(std::fread(dst, 1, size, f));
    std::fclose(f);
    return n == size;
}

bool haveRoms = false;

void loadRoms()
{
    haveRoms =
        loadRomFile("roms/basic.bin",
            _binary_roms_basic_bin_start, 8192) &&
        loadRomFile("roms/kernal.bin",
            _binary_roms_kernal_bin_start, 8192) &&
        loadRomFile("roms/chargen.bin",
            _binary_roms_chargen_bin_start, 4096);
}

/* The screen codes of "COMMODORE" on line 0 of the boot banner and
 * of "READY." somewhere below it (A=1 ... Z=26, "."=$2e). */
const uint8_t COMMODORE[] = { 0x03, 0x0f, 0x0d, 0x0d, 0x0f, 0x04, 0x0f,
                              0x12, 0x05 };
const uint8_t READY[] = { 0x12, 0x05, 0x01, 0x04, 0x19, 0x2e };

bool screenContains(const Memory& m, const uint8_t* seq, unsigned n)
{
    for (unsigned i = 0; i + n <= 0x03e8; ++i) {
        bool hit = true;
        for (unsigned k = 0; k < n; ++k) {
            if (m.ram(static_cast<uint16_t>(0x0400 + i + k)) != seq[k]) {
                hit = false;
                break;
            }
        }
        if (hit) {
            return true;
        }
    }
    return false;
}

char screenChar(uint8_t c)
{
    if (c < 0x20) {
        return static_cast<char>((c + 0x40) & 0x7f); // 1..26 -> A..Z
    }
    if (c < 0x80) {
        return static_cast<char>(c);
    }
    return '?'; // reverse video
}

void printScreenLine(const Memory& m, uint16_t base)
{
    std::printf("     |");
    for (unsigned i = 0; i < 40; ++i) {
        std::printf("%c", screenChar(m.ram(static_cast<uint16_t>(base + i))));
    }
    std::printf("|\n");
}

/*
 * Every character Keymap::find() can press has to be found under
 * the same position in the decode tables of the real KERNAL: $EB81
 * for the plain key, $EBC2 for shift + key. That catches a wrong
 * row, column or shift flag in the binding table, and the reverse:
 * every printable character either has a binding or is one of the
 * few the machine has no key for.
 */
void testKeymap()
{
    if (!haveRoms) {
        std::printf("SKIP: roms/ does not contain all three images, "
                    "keymap test not run\n");
        return;
    }
    cur = "keymap";
    loadRoms(); // the instruction tests moved bytes in the images

    const uint8_t* plain = _binary_roms_kernal_bin_start + 0x0b81; // $EB81
    const uint8_t* shifted = _binary_roms_kernal_bin_start + 0x0bc2; // $EBC2

    /* \ ^ _ ` { | } ~ : the C64 keyboard has no key for these. */
    const char* noKey = "\\^_`{|}~";

    for (int c = 0x20; c <= 0x7e; ++c) {
        KeyPos key{0, 0, false};
        const bool found = Keymap::find(static_cast<char>(c), key);
        if (std::strchr(noKey, c) != nullptr) {
            check(!found, "char %02x should have no key, but maps to "
                "row %u col %u", c, key.row, key.col);
            continue;
        }
        check(found, "char %02x (%c) has no key binding", c, c);
        if (!found) {
            continue;
        }
        const uint8_t want = (c >= 'a' && c <= 'z')
            ? static_cast<uint8_t>(c - 0x20) : static_cast<uint8_t>(c);
        const uint8_t* table = key.shift ? shifted : plain;
        const uint8_t got = table[key.row * 8 + key.col];
        check(got == want, "char %02x (%c) -> row %u col %u shift %d: "
            "rom %02x, want %02x", c, c, key.row, key.col,
            key.shift ? 1 : 0, got, want);
    }

    /* the control characters of the serial input */
    const struct { char c; uint8_t want; } special[] = {
        { '\n', 0x0d }, { '\r', 0x0d },   /* RETURN */
        { 0x7f, 0x14 }, { 0x08, 0x14 },   /* DEL */
        { 0x03, 0x03 },                   /* RUN/STOP */
    };
    for (const auto& s : special) {
        KeyPos key{0, 0, false};
        const bool found = Keymap::find(s.c, key);
        check(found, "control char %02x has no key",
            static_cast<unsigned>(s.c));
        if (!found) {
            continue;
        }
        const uint8_t* table = key.shift ? shifted : plain;
        const uint8_t got = table[key.row * 8 + key.col];
        check(got == s.want, "control %02x -> row %u col %u: rom %02x, "
            "want %02x", static_cast<unsigned>(s.c), key.row, key.col,
            got, s.want);
    }
}

/*
 * The escape sequences of the terminal have to end at the same
 * matrix positions as the keys they stand for: the plain or shifted
 * decode table of the KERNAL must return the screen code of that key
 * (CRSR down is $0e, F1 $84, HOME $13, and the even function keys
 * are shift + their partner). A wrong row, column or shift flag in
 * the sequence table fails here like in the character table.
 */
void testKeySeq()
{
    if (!haveRoms) {
        std::printf("SKIP: roms/ does not contain all three images, "
                    "key sequence test not run\n");
        return;
    }
    cur = "keyseq";
    loadRoms();

    const uint8_t* plain = _binary_roms_kernal_bin_start + 0x0b81; // $EB81
    const uint8_t* shifted = _binary_roms_kernal_bin_start + 0x0bc2; // $EBC2

    const struct {
        const char* seq;
        uint8_t len;
        uint8_t row;
        uint8_t col;
        bool shift;
        uint8_t code;
    } cases[] = {
        /* the cursor keys: the codes the KERNAL decodes them to */
        { "\x1b[A",   3, 0, 7, true,  0x91 }, /* up = SHIFT + CRSR down */
        { "\x1b[B",   3, 0, 7, false, 0x11 }, /* down = CRSR down */
        { "\x1b[C",   3, 0, 2, false, 0x1d }, /* right = CRSR right */
        { "\x1b[D",   3, 0, 2, true,  0x9d }, /* left = SHIFT + right */
        /* the four F keys and their shift partners */
        { "\x1b[11~", 5, 0, 4, false, 0x85 }, /* F1 */
        { "\x1b[12~", 5, 0, 4, true,  0x89 }, /* F2 = SHIFT + F1 */
        { "\x1b[13~", 5, 0, 5, false, 0x86 }, /* F3 */
        { "\x1b[14~", 5, 0, 5, true,  0x8a }, /* F4 */
        { "\x1b[15~", 5, 0, 6, false, 0x87 }, /* F5 */
        { "\x1b[16~", 5, 0, 6, true,  0x8b }, /* F6 */
        { "\x1b[17~", 5, 0, 3, false, 0x88 }, /* F7 */
        { "\x1b[18~", 5, 0, 3, true,  0x8c }, /* F8 */
        { "\x1bOP",   3, 0, 4, false, 0x85 }, /* F1, SS3 spelling */
        { "\x1bOQ",   3, 0, 4, true,  0x89 }, /* F2, SS3 spelling */
        { "\x1b[H",   3, 6, 3, false, 0x13 }, /* HOME */
        { "\x1b[1~",  4, 6, 3, false, 0x13 }, /* HOME */
        { "\x1b[3~",  4, 0, 0, false, 0x14 }, /* DEL */
        { "\x1b[2~",  4, 0, 0, true,  0x94 }, /* INST = SHIFT + DEL */
    };

    for (const auto& c : cases) {
        KeyPos key{0, 0, false};
        const bool found = Keymap::findSequence(c.seq, c.len, key);
        check(found, "sequence len %u not found", c.len);
        if (!found) {
            continue;
        }
        check(key.row == c.row && key.col == c.col
                && key.shift == c.shift,
            "sequence len %u: row %u col %u shift %d, want %u %u %d",
            c.len, key.row, key.col, key.shift ? 1 : 0,
            c.row, c.col, c.shift ? 1 : 0);
        const uint8_t* table = key.shift ? shifted : plain;
        const uint8_t got = table[key.row * 8 + key.col];
        check(got == c.code, "sequence len %u: rom %02x, want %02x",
            c.len, got, c.code);
    }

    /* Sequences the machine has no key for must not map. */
    KeyPos key{0, 0, false};
    check(!Keymap::findSequence("\x1b[5~", 4, key), "page up has no key");
    check(!Keymap::findSequence("\x1b[6~", 4, key), "page down has no key");
    check(!Keymap::findSequence("\x1b", 1, key), "lone ESC has no key");
}

/*
 * Runs the real ROMs from the reset vector with the same loop
 * C64::main() uses in the kernel: step the CPU, tick both CIAs and
 * the VIC with the consumed cycles and raise the interrupt lines.
 * The screen has to be cleared first (the same gate the
 * Arduino-C64-Emulator uses) and then show the BASIC banner with
 * READY. on it. A pc in page 0 at any time counts as a crash; the
 * history ring shows the way there.
 */
void runBoot()
{
    cur = "boot";
    if (!haveRoms) {
        std::printf("SKIP: roms/ does not contain all three images, "
                    "boot test not run\n");
        return;
    }

    // The instruction tests moved the reset vector, load again.
    loadRoms();

    Cia bootCia1;
    Cia bootCia2;
    Vic bootVic;
    Memory bootMem;
    bootMem.setDevices(&bootCia1, &bootCia2, &bootVic);
    Cpu6510 bootCpu(bootMem);
    bootCpu.reset();
    histReset();

    const unsigned budget = 20000000; // cycles
    unsigned long long cycles = 0;
    unsigned steps = 0;
    unsigned irqs = 0;
    bool irqLevel = false;
    bool cleared = false;
    bool banner = false;
    bool done = false;
    bool crashed = false;

    /*
     * One instruction with the interrupt lines the kernel uses.
     * The boot loop and the typing below both run on it; a pc in
     * page 0 at any time counts as a crash.
     */
    auto stepOne = [&]() -> bool {
        const uint16_t pc = bootCpu.pc();
        /*
         * A pc in page 0 counts as a crash, with one exception:
         * BASIC scans its input with CHRGET, which the KERNAL
         * copies into zero page at $0073-$008A during the reset.
         * The operand of its LDA sits on $7A/$7B, the txtptr, so
         * the instruction reads the character at the basic pointer.
         */
        if (pc < 0x0200 && (pc < 0x0073 || pc > 0x008a)) {
            crashed = true;
            return false;
        }
        histAdd(pc, bootMem.read(pc));
        const unsigned used = bootCpu.step();
        bootCia1.tick(used);
        bootCia2.tick(used);
        bootVic.tick(used);
        const bool level = bootCia1.irq() || bootVic.irq();
        if (level && !irqLevel) {
            ++irqs;
        }
        irqLevel = level;
        bootCpu.setIrq(level);
        bootCpu.setNmi(bootCia2.irq());
        cycles += used;
        ++steps;
        return true;
    };

    while (cycles < budget) {
        if (!stepOne()) {
            break;
        }
        if (!cleared && bootMem.ram(0x0400) == 0x20) {
            cleared = true;
        }
        if (cleared && !banner) {
            banner = screenContains(bootMem, COMMODORE, sizeof(COMMODORE));
        }
        if (banner && screenContains(bootMem, READY, sizeof(READY))) {
            done = true;
            break;
        }
    }

    ++checks;
    if (done) {
        const uint16_t txttab = static_cast<uint16_t>(
            bootMem.ram(0x002b) | (bootMem.ram(0x002c) << 8));
        const uint16_t top = static_cast<uint16_t>(
            bootMem.ram(0x0037) | (bootMem.ram(0x0038) << 8));
        const uint16_t memlo = static_cast<uint16_t>(
            bootMem.ram(0x0281) | (bootMem.ram(0x0282) << 8));
        const uint16_t memhi = static_cast<uint16_t>(
            bootMem.ram(0x0283) | (bootMem.ram(0x0284) << 8));
        std::printf("boot: READY. on the screen after %llu cycles "
                    "(%u instructions)\n", cycles, steps);
        std::printf("     txttab=%04x top=%04x membot=%04x memtop=%04x "
                    "free=%d border=%u bg=%u\n",
            txttab, top, memlo, memhi, top - txttab,
            bootVic.border(), bootVic.background());
        /* Point of reference for the interrupt rate below. */
        const unsigned long long readyCycles = cycles;
        const unsigned irqsReady = irqs;

        /*
         * The keyboard: press the keys of a command through the
         * matrix exactly like C64::keyboard() does it in the frame
         * loop (4 frames down, 2 frames up) and let BASIC answer.
         */
        const unsigned long long frame = 312 * 63; // one PAL frame
        const char* cmd = "PRINT 40+2\n";
        bool typed = true;
        for (const char* c = cmd; *c != '\0'; ++c) {
            KeyPos key{0, 0, false};
            if (!Keymap::find(*c, key)) {
                typed = false;
                break;
            }
            bootCia1.key(key.row, key.col, true);
            if (key.shift) {
                bootCia1.key(1, 7, true); // left shift
            }
            unsigned long long until = cycles + 4 * frame;
            while (cycles < until && stepOne()) {
            }
            bootCia1.key(key.row, key.col, false);
            if (key.shift) {
                bootCia1.key(1, 7, false);
            }
            until = cycles + 2 * frame;
            while (cycles < until && stepOne()) {
            }
            if (crashed) {
                typed = false;
                break;
            }
        }

        ++checks;
        if (!typed) {
            ++failures;
            std::printf("FAIL: boot: typing crashed into page 0 at "
                        "pc=%04x after %llu cycles\n",
                bootCpu.pc(), cycles);
            std::printf("     history:\n");
            histPrint();
            return;
        }

        /* "42" as screen codes, the answer of the command. */
        const uint8_t ANSWER[] = { 0x34, 0x32 };
        bool answered = false;
        const unsigned long long limit = cycles + 2000000;
        while (cycles < limit && stepOne()) {
            if (screenContains(bootMem, ANSWER, sizeof(ANSWER))) {
                answered = true;
                break;
            }
        }

        ++checks;
        if (answered) {
            std::printf("boot: typed \"PRINT 40+2\" through the matrix, "
                        "the answer 42 is on the screen after %llu "
                        "cycles\n", cycles);
        } else {
            ++failures;
            std::printf("FAIL: boot: no 42 on the screen after typing "
                        "(pc=%04x irqs=%u)\n", bootCpu.pc(), irqs);
            std::printf("     kbd buffer=%u ddrA=%02x ddrB=%02x "
                        "portA=%02x\n",
                bootMem.ram(0x00c6), bootCia1.read(0x02),
                bootCia1.read(0x03), bootCia1.read(0x00));
            std::printf("     screen:\n");
            for (uint16_t line = 0; line < 8; ++line) {
                printScreenLine(bootMem,
                    static_cast<uint16_t>(0x0400 + line * 40));
            }
        }

        /*
         * The keyboard scan hangs on the system timer: it has to keep
         * firing throughout the typing, at the KERNAL's 60 Hz (one
         * interrupt per 16667 cycles, checked with a margin).
         */
        const unsigned rate = static_cast<unsigned>(
            (cycles - readyCycles) / 20000);
        check(irqs - irqsReady >= rate,
            "only %u interrupts in %llu cycles since READY., want at "
            "least %u", irqs - irqsReady, cycles - readyCycles, rate);
        return;
    }

    ++failures;
    if (crashed) {
        std::printf("FAIL: boot crashed into page 0 at pc=%04x after "
                    "%llu cycles\n", bootCpu.pc(), cycles);
    } else {
        std::printf("FAIL: boot did not reach READY. within %u cycles "
                    "(cleared=%d banner=%d pc=%04x)\n",
            budget, cleared ? 1 : 0, banner ? 1 : 0, bootCpu.pc());
    }
    std::printf("     registers: a=%02x x=%02x y=%02x p=%02x sp=%02x\n",
        bootCpu.a(), bootCpu.x(), bootCpu.y(), bootCpu.p(), bootCpu.sp());
    std::printf("     history:\n");
    histPrint();
    std::printf("     screen:\n");
    printScreenLine(bootMem, 0x0400);
    printScreenLine(bootMem, 0x0428);
    printScreenLine(bootMem, 0x0450);
    printScreenLine(bootMem, 0x0478);
}

} // namespace

int main()
{
    loadRoms();

    for (const Case& c : CASES) {
        runCase(c);
    }
    testIrq();
    testNmi();
    runSwitchCoverage();
    testKeymap();
    testKeySeq();
    runBoot();

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

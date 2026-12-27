/*
 * Host side test for the C64 disassembler (src/c64/Dis6502.cpp) and
 * the opcode table both it and the CPU share (src/c64/Opcodes.cpp).
 *
 * Run with "make test". Four parts:
 *
 *  - table: every opcode has a mnemonic of at most three characters
 *    and a valid addressing mode,
 *  - reference: mnemonic, addressing mode and cycle count of all 256
 *    opcodes against the canonical NMOS 6502 table from 6502.org,
 *  - synthetic: one instruction per addressing mode in a crafted
 *    image, checked against golden lines and lengths,
 *  - kernal: golden lines from the real ROM at 0xe000 (skipped with a
 *    note when roms/ does not contain the image).
 *
 * As a tool the binary can also disassemble a ROM range:
 *
 *   tests/dis6502_test dump roms/kernal-906145-02.bin e000 fd50 fd90
 */
#include <cstdio>
#include <cstring>

#include "c64/Dis6502.hpp"
#include "c64/Opcodes.hpp"

namespace {

int checks = 0;
int failures = 0;

void runTable()
{
    for (int op = 0; op < 256; ++op) {
        ++checks;
        if (OPNAMES[op] == nullptr) {
            std::printf("FAIL: opcode %02x has no mnemonic\n", op);
            ++failures;
            continue;
        }
        ++checks;
        if (std::strlen(OPNAMES[op]) > 3) {
            std::printf("FAIL: opcode %02x mnemonic \"%s\" longer than 3\n",
                op, OPNAMES[op]);
            ++failures;
        }
        ++checks;
        const unsigned len = opLength(OPS[op].mode);
        if (len < 1 || len > 3) {
            std::printf("FAIL: opcode %02x length %u\n", op, len);
            ++failures;
        }
    }
}

/*
 * Golden reference of the official 6502 instruction set: mnemonic,
 * addressing mode and base cycle count of the 151 documented opcodes,
 * taken from the NMOS 6502 opcode table at
 * 6502.org/tutorials/6502opcodes.html (John Pickens, Bruce Clark,
 * Ed Spittles). The cycles are the base values; the "+" of the
 * reference is the page crossing penalty the CPU adds while the
 * effective address is calculated, so it is not listed here.
 *
 * The 105 opcodes the reference does not document are checked against
 * the emulator's own convention (see Opcodes.hpp): an implied two
 * cycle NOP with the mnemonic "???".
 */
struct Ref {
    const char* name;
    uint8_t mode;
    uint8_t cycles;
};

const Ref REF[256] = {
    /* $00 */ {"BRK",M_IMP,7},{"ORA",M_IZX,6},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"ORA",M_ZP,3},{"ASL",M_ZP,5},{"???",M_IMP,2},
    /* $08 */ {"PHP",M_IMP,3},{"ORA",M_IMM,2},{"ASL",M_ACC,2},{"???",M_IMP,2},{"???",M_IMP,2},{"ORA",M_ABS,4},{"ASL",M_ABS,6},{"???",M_IMP,2},
    /* $10 */ {"BPL",M_REL,2},{"ORA",M_IZY,5},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"ORA",M_ZPX,4},{"ASL",M_ZPX,6},{"???",M_IMP,2},
    /* $18 */ {"CLC",M_IMP,2},{"ORA",M_ABY,4},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"ORA",M_ABX,4},{"ASL",M_ABX,7},{"???",M_IMP,2},
    /* $20 */ {"JSR",M_ABS,6},{"AND",M_IZX,6},{"???",M_IMP,2},{"???",M_IMP,2},{"BIT",M_ZP,3},{"AND",M_ZP,3},{"ROL",M_ZP,5},{"???",M_IMP,2},
    /* $28 */ {"PLP",M_IMP,4},{"AND",M_IMM,2},{"ROL",M_ACC,2},{"???",M_IMP,2},{"BIT",M_ABS,4},{"AND",M_ABS,4},{"ROL",M_ABS,6},{"???",M_IMP,2},
    /* $30 */ {"BMI",M_REL,2},{"AND",M_IZY,5},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"AND",M_ZPX,4},{"ROL",M_ZPX,6},{"???",M_IMP,2},
    /* $38 */ {"SEC",M_IMP,2},{"AND",M_ABY,4},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"AND",M_ABX,4},{"ROL",M_ABX,7},{"???",M_IMP,2},
    /* $40 */ {"RTI",M_IMP,6},{"EOR",M_IZX,6},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"EOR",M_ZP,3},{"LSR",M_ZP,5},{"???",M_IMP,2},
    /* $48 */ {"PHA",M_IMP,3},{"EOR",M_IMM,2},{"LSR",M_ACC,2},{"???",M_IMP,2},{"JMP",M_ABS,3},{"EOR",M_ABS,4},{"LSR",M_ABS,6},{"???",M_IMP,2},
    /* $50 */ {"BVC",M_REL,2},{"EOR",M_IZY,5},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"EOR",M_ZPX,4},{"LSR",M_ZPX,6},{"???",M_IMP,2},
    /* $58 */ {"CLI",M_IMP,2},{"EOR",M_ABY,4},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"EOR",M_ABX,4},{"LSR",M_ABX,7},{"???",M_IMP,2},
    /* $60 */ {"RTS",M_IMP,6},{"ADC",M_IZX,6},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"ADC",M_ZP,3},{"ROR",M_ZP,5},{"???",M_IMP,2},
    /* $68 */ {"PLA",M_IMP,4},{"ADC",M_IMM,2},{"ROR",M_ACC,2},{"???",M_IMP,2},{"JMP",M_IND,5},{"ADC",M_ABS,4},{"ROR",M_ABS,6},{"???",M_IMP,2},
    /* $70 */ {"BVS",M_REL,2},{"ADC",M_IZY,5},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"ADC",M_ZPX,4},{"ROR",M_ZPX,6},{"???",M_IMP,2},
    /* $78 */ {"SEI",M_IMP,2},{"ADC",M_ABY,4},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"ADC",M_ABX,4},{"ROR",M_ABX,7},{"???",M_IMP,2},
    /* $80 */ {"???",M_IMP,2},{"STA",M_IZX,6},{"???",M_IMP,2},{"???",M_IMP,2},{"STY",M_ZP,3},{"STA",M_ZP,3},{"STX",M_ZP,3},{"???",M_IMP,2},
    /* $88 */ {"DEY",M_IMP,2},{"???",M_IMP,2},{"TXA",M_IMP,2},{"???",M_IMP,2},{"STY",M_ABS,4},{"STA",M_ABS,4},{"STX",M_ABS,4},{"???",M_IMP,2},
    /* $90 */ {"BCC",M_REL,2},{"STA",M_IZY,6},{"???",M_IMP,2},{"???",M_IMP,2},{"STY",M_ZPX,4},{"STA",M_ZPX,4},{"STX",M_ZPY,4},{"???",M_IMP,2},
    /* $98 */ {"TYA",M_IMP,2},{"STA",M_ABY,5},{"TXS",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"STA",M_ABX,5},{"???",M_IMP,2},{"???",M_IMP,2},
    /* $a0 */ {"LDY",M_IMM,2},{"LDA",M_IZX,6},{"LDX",M_IMM,2},{"???",M_IMP,2},{"LDY",M_ZP,3},{"LDA",M_ZP,3},{"LDX",M_ZP,3},{"???",M_IMP,2},
    /* $a8 */ {"TAY",M_IMP,2},{"LDA",M_IMM,2},{"TAX",M_IMP,2},{"???",M_IMP,2},{"LDY",M_ABS,4},{"LDA",M_ABS,4},{"LDX",M_ABS,4},{"???",M_IMP,2},
    /* $b0 */ {"BCS",M_REL,2},{"LDA",M_IZY,5},{"???",M_IMP,2},{"???",M_IMP,2},{"LDY",M_ZPX,4},{"LDA",M_ZPX,4},{"LDX",M_ZPY,4},{"???",M_IMP,2},
    /* $b8 */ {"CLV",M_IMP,2},{"LDA",M_ABY,4},{"TSX",M_IMP,2},{"???",M_IMP,2},{"LDY",M_ABX,4},{"LDA",M_ABX,4},{"LDX",M_ABY,4},{"???",M_IMP,2},
    /* $c0 */ {"CPY",M_IMM,2},{"CMP",M_IZX,6},{"???",M_IMP,2},{"???",M_IMP,2},{"CPY",M_ZP,3},{"CMP",M_ZP,3},{"DEC",M_ZP,5},{"???",M_IMP,2},
    /* $c8 */ {"INY",M_IMP,2},{"CMP",M_IMM,2},{"DEX",M_IMP,2},{"???",M_IMP,2},{"CPY",M_ABS,4},{"CMP",M_ABS,4},{"DEC",M_ABS,6},{"???",M_IMP,2},
    /* $d0 */ {"BNE",M_REL,2},{"CMP",M_IZY,5},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"CMP",M_ZPX,4},{"DEC",M_ZPX,6},{"???",M_IMP,2},
    /* $d8 */ {"CLD",M_IMP,2},{"CMP",M_ABY,4},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"CMP",M_ABX,4},{"DEC",M_ABX,7},{"???",M_IMP,2},
    /* $e0 */ {"CPX",M_IMM,2},{"SBC",M_IZX,6},{"???",M_IMP,2},{"???",M_IMP,2},{"CPX",M_ZP,3},{"SBC",M_ZP,3},{"INC",M_ZP,5},{"???",M_IMP,2},
    /* $e8 */ {"INX",M_IMP,2},{"SBC",M_IMM,2},{"NOP",M_IMP,2},{"???",M_IMP,2},{"CPX",M_ABS,4},{"SBC",M_ABS,4},{"INC",M_ABS,6},{"???",M_IMP,2},
    /* $f0 */ {"BEQ",M_REL,2},{"SBC",M_IZY,5},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"SBC",M_ZPX,4},{"INC",M_ZPX,6},{"???",M_IMP,2},
    /* $f8 */ {"SED",M_IMP,2},{"SBC",M_ABY,4},{"???",M_IMP,2},{"???",M_IMP,2},{"???",M_IMP,2},{"SBC",M_ABX,4},{"INC",M_ABX,7},{"???",M_IMP,2},
};

/*
 * Compares the shared table against the reference: the mnemonic of
 * every opcode and mode plus cycles of all of them, so that a typo
 * like "CMP" for CPY at $c4 or a missing instruction is caught even
 * when the mnemonic still looks plausible.
 */
void runReference()
{
    for (int op = 0; op < 256; ++op) {
        ++checks;
        if (OPNAMES[op] == nullptr || std::strcmp(OPNAMES[op], REF[op].name) != 0) {
            ++failures;
            std::printf("FAIL: opcode %02x mnemonic \"%s\", reference \"%s\"\n",
                op, OPNAMES[op] == nullptr ? "(null)" : OPNAMES[op],
                REF[op].name);
        }
        ++checks;
        if (OPS[op].mode != REF[op].mode) {
            ++failures;
            std::printf("FAIL: opcode %02x (%s) mode %u, reference %u\n",
                op, REF[op].name, OPS[op].mode, REF[op].mode);
        }
        ++checks;
        if (OPS[op].cycles != REF[op].cycles) {
            ++failures;
            std::printf("FAIL: opcode %02x (%s) cycles %u, reference %u\n",
                op, REF[op].name, OPS[op].cycles, REF[op].cycles);
        }
    }
}

/*
 * The synthetic image holds one instruction per addressing mode, laid
 * out back to back from 0x1000, so walking it with the returned
 * lengths has to end exactly behind the last instruction.
 */
unsigned char image[0x10000];

uint8_t imgRead(void*, uint16_t addr)
{
    return image[addr];
}

void buildSynthetic()
{
    std::memset(image, 0, sizeof(image));
    struct Code {
        uint16_t addr;
        uint8_t len;
        uint8_t bytes[3];
    };
    static const Code code[] = {
        { 0x1000, 1, { 0xea } },             // NOP
        { 0x1001, 1, { 0x0a } },             // ASL A
        { 0x1002, 2, { 0xa9, 0x42 } },       // LDA #$42
        { 0x1004, 2, { 0xa5, 0x10 } },       // LDA $10
        { 0x1006, 2, { 0xb5, 0x10 } },       // LDA $10,X
        { 0x1008, 2, { 0xb6, 0x10 } },       // LDX $10,Y
        { 0x100a, 3, { 0x8d, 0x34, 0x12 } }, // STA $1234
        { 0x100d, 3, { 0x9d, 0x34, 0x12 } }, // STA $1234,X
        { 0x1010, 3, { 0x99, 0x34, 0x12 } }, // STA $1234,Y
        { 0x1013, 3, { 0x6c, 0x34, 0x12 } }, // JMP ($1234)
        { 0x1016, 2, { 0xa1, 0x10 } },       // LDA ($10,X)
        { 0x1018, 2, { 0xb1, 0x10 } },       // LDA ($10),Y
        { 0x101a, 2, { 0xd0, 0x7e } },       // BNE forward
        { 0x101c, 2, { 0xd0, 0xfc } },       // BNE backward
        { 0x101e, 1, { 0x00 } },             // BRK
        { 0x101f, 1, { 0x02 } },             // unused
        { 0x1020, 3, { 0x20, 0x02, 0xfd } }, // JSR $fd02
    };
    for (const Code& c : code) {
        for (uint8_t i = 0; i < c.len; ++i) {
            image[c.addr + i] = c.bytes[i];
        }
    }
}

struct Golden {
    uint16_t addr;
    unsigned len;
    const char* text;
};

const Golden SYNTH[] = {
    { 0x1000, 1, "1000: ea       NOP" },
    { 0x1001, 1, "1001: 0a       ASL A" },
    { 0x1002, 2, "1002: a9 42    LDA #$42" },
    { 0x1004, 2, "1004: a5 10    LDA $10" },
    { 0x1006, 2, "1006: b5 10    LDA $10,X" },
    { 0x1008, 2, "1008: b6 10    LDX $10,Y" },
    { 0x100a, 3, "100a: 8d 34 12 STA $1234" },
    { 0x100d, 3, "100d: 9d 34 12 STA $1234,X" },
    { 0x1010, 3, "1010: 99 34 12 STA $1234,Y" },
    { 0x1013, 3, "1013: 6c 34 12 JMP ($1234)" },
    { 0x1016, 2, "1016: a1 10    LDA ($10,X)" },
    { 0x1018, 2, "1018: b1 10    LDA ($10),Y" },
    { 0x101a, 2, "101a: d0 7e    BNE $109a" },
    { 0x101c, 2, "101c: d0 fc    BNE $101a" },
    { 0x101e, 1, "101e: 00       BRK" },
    { 0x101f, 1, "101f: 02       ???" },
    { 0x1020, 3, "1020: 20 02 fd JSR $fd02" },
};

const Golden KERNAL[] = {
    { 0xfce2, 2, "fce2: a2 ff    LDX #$ff" },
    { 0xfce4, 1, "fce4: 78       SEI" },
    { 0xfce7, 3, "fce7: 20 02 fd JSR $fd02" },
    { 0xfcea, 2, "fcea: d0 03    BNE $fcef" },
    { 0xfcec, 3, "fcec: 6c 00 80 JMP ($8000)" },
    { 0xfcfe, 1, "fcfe: 58       CLI" },
    { 0xfcff, 3, "fcff: 6c 00 a0 JMP ($a000)" },
    { 0xfd53, 3, "fd53: 99 02 00 STA $0002,Y" },
    { 0xfd73, 2, "fd73: 91 c1    STA ($c1),Y" },
    { 0xfd84, 2, "fd84: d0 e8    BNE $fd6e" },
    { 0xfd9a, 1, "fd9a: 60       RTS" },
    { 0xff48, 1, "ff48: 48       PHA" },
    { 0xff4e, 3, "ff4e: bd 04 01 LDA $0104,X" },
    { 0xff51, 2, "ff51: 29 10    AND #$10" },
    { 0xff53, 2, "ff53: f0 03    BEQ $ff58" },
    { 0xff55, 3, "ff55: 6c 16 03 JMP ($0316)" },
    { 0xff5b, 3, "ff5b: 20 18 e5 JSR $e518" },
    { 0xff80, 1, "ff80: 00       BRK" },
};

void runGolden(const char* what, const Golden* cases, size_t count,
    Dis6502::Reader reader, void* ctx)
{
    /* LINE_MAX bytes for the line plus a canary behind it */
    char buf[Dis6502::LINE_MAX + 8];
    std::memset(buf + Dis6502::LINE_MAX, 0xAA, 8);

    for (size_t i = 0; i < count; ++i) {
        const Golden& g = cases[i];
        const unsigned len = Dis6502::line(g.addr, reader, ctx, buf);

        ++checks;
        if (len != g.len) {
            ++failures;
            std::printf("FAIL: %s %04x: length %u, want %u\n",
                what, g.addr, len, g.len);
        }

        ++checks;
        if (std::strcmp(buf, g.text) != 0) {
            ++failures;
            std::printf("FAIL: %s %04x:\n  got  \"%s\"\n  want \"%s\"\n",
                what, g.addr, buf, g.text);
        }

        ++checks;
        bool canary = true;
        for (unsigned k = 0; k < 8; ++k) {
            if (buf[Dis6502::LINE_MAX + k] != static_cast<char>(0xAA)) {
                canary = false;
            }
        }
        if (!canary) {
            ++failures;
            std::printf("FAIL: %s %04x: wrote beyond LINE_MAX\n",
                what, g.addr);
        }
    }
}

/// Walk the synthetic image; the lengths have to add up exactly.
void runWalk()
{
    char buf[Dis6502::LINE_MAX];
    uint16_t addr = 0x1000;
    int steps = 0;
    while (addr < 0x1023 && steps < 100) {
        addr = static_cast<uint16_t>(
            addr + Dis6502::line(addr, imgRead, nullptr, buf));
        ++steps;
    }
    ++checks;
    if (addr != 0x1023 || steps != 17) {
        ++failures;
        std::printf("FAIL: walk ended at %04x after %d steps, "
                    "want 1023 after 17\n", addr, steps);
    }
}

unsigned char rom[0x10000];
uint16_t romBase = 0;
size_t romSize = 0;

uint8_t romRead(void*, uint16_t addr)
{
    if (addr >= romBase && static_cast<size_t>(addr - romBase) < romSize) {
        return rom[addr - romBase];
    }
    return 0;
}

bool loadRom(const char* path, uint16_t base)
{
    std::FILE* f = std::fopen(path, "rb");
    if (f == nullptr) {
        return false;
    }
    romSize = std::fread(rom, 1, sizeof(rom), f);
    std::fclose(f);
    romBase = base;
    return romSize > 0;
}

uint16_t parseHex(const char* str)
{
    uint16_t value = 0;
    for (int i = 0; str[i] != '\0'; ++i) {
        const char c = str[i];
        uint8_t digit;
        if (c >= '0' && c <= '9') {
            digit = static_cast<uint8_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = static_cast<uint8_t>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            digit = static_cast<uint8_t>(c - 'A' + 10);
        } else {
            break;
        }
        value = static_cast<uint16_t>((value << 4) | digit);
    }
    return value;
}

/// "dump <rom> <base> <start> <end>": disassemble a ROM range.
int dump(int argc, char** argv)
{
    if (argc != 6 || !loadRom(argv[2], parseHex(argv[3]))) {
        std::printf("cannot read %s\n", argc >= 3 ? argv[2] : "?");
        return 1;
    }
    uint16_t addr = parseHex(argv[4]);
    const uint16_t end = parseHex(argv[5]);
    char buf[Dis6502::LINE_MAX];
    while (addr < end) {
        const unsigned len = Dis6502::line(addr, romRead, nullptr, buf);
        std::printf("%s\n", buf);
        addr = static_cast<uint16_t>(addr + len);
    }
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc > 1 && std::strcmp(argv[1], "dump") == 0) {
        return dump(argc, argv);
    }

    runTable();
    runReference();

    buildSynthetic();
    runGolden("synthetic", SYNTH, sizeof(SYNTH) / sizeof(SYNTH[0]),
        imgRead, nullptr);
    runWalk();

    if (loadRom("roms/kernal-906145-02.bin", 0xe000)) {
        runGolden("kernal", KERNAL, sizeof(KERNAL) / sizeof(KERNAL[0]),
            romRead, nullptr);
    } else {
        std::printf("SKIP: roms/kernal-906145-02.bin not found\n");
    }

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

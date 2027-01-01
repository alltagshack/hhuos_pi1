#include "c64/Opcodes.hpp"

/*
 * The mode and cycle rows are the table that used to live in
 * Cpu6510.cpp, moved here unchanged so that the disassembler sees
 * exactly the instructions the CPU executes.
 *
 * Besides the official set the table describes the undocumented
 * opcodes that real programs do execute - loaders and cracktros
 * above all: the combined loads and stores (LAX, SAX), the read
 * modify write pairs (SLO, RLA, SRE, RRA, DCP, ISC), the immediate
 * combinations (ANC, ALR, ARR, SBX) and the NOPs that swallow one
 * to three operand bytes. The opcodes no program uses (KIL, the
 * unstable ANE/XAA and LAX #, LAS and the SHA/SHX/SHY/TAS family)
 * keep their implied two cycle NOP description.
 */
const Op OPS[256] = {
    /* $00 */ {M_IMP,7},{M_IZX,6},{M_IMP,2},{M_IZX,8},{M_ZP,3},{M_ZP,3},{M_ZP,5},{M_ZP,5},
    /* $08 */ {M_IMP,3},{M_IMM,2},{M_ACC,2},{M_IMM,2},{M_ABS,4},{M_ABS,4},{M_ABS,6},{M_ABS,6},
    /* $10 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IZY,8},{M_ZPX,4},{M_ZPX,4},{M_ZPX,6},{M_ZPX,6},
    /* $18 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_ABY,7},{M_ABX,4},{M_ABX,4},{M_ABX,7},{M_ABX,7},
    /* $20 */ {M_ABS,6},{M_IZX,6},{M_IMP,2},{M_IZX,8},{M_ZP,3},{M_ZP,3},{M_ZP,5},{M_ZP,5},
    /* $28 */ {M_IMP,4},{M_IMM,2},{M_ACC,2},{M_IMM,2},{M_ABS,4},{M_ABS,4},{M_ABS,6},{M_ABS,6},
    /* $30 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IZY,8},{M_ZPX,4},{M_ZPX,4},{M_ZPX,6},{M_ZPX,6},
    /* $38 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_ABY,7},{M_ABX,4},{M_ABX,4},{M_ABX,7},{M_ABX,7},
    /* $40 */ {M_IMP,6},{M_IZX,6},{M_IMP,2},{M_IZX,8},{M_ZP,3},{M_ZP,3},{M_ZP,5},{M_ZP,5},
    /* $48 */ {M_IMP,3},{M_IMM,2},{M_ACC,2},{M_IMM,2},{M_ABS,3},{M_ABS,4},{M_ABS,6},{M_ABS,6},
    /* $50 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IZY,8},{M_ZPX,4},{M_ZPX,4},{M_ZPX,6},{M_ZPX,6},
    /* $58 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_ABY,7},{M_ABX,4},{M_ABX,4},{M_ABX,7},{M_ABX,7},
    /* $60 */ {M_IMP,6},{M_IZX,6},{M_IMP,2},{M_IZX,8},{M_ZP,3},{M_ZP,3},{M_ZP,5},{M_ZP,5},
    /* $68 */ {M_IMP,4},{M_IMM,2},{M_ACC,2},{M_IMM,2},{M_IND,5},{M_ABS,4},{M_ABS,6},{M_ABS,6},
    /* $70 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IZY,8},{M_ZPX,4},{M_ZPX,4},{M_ZPX,6},{M_ZPX,6},
    /* $78 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_ABY,7},{M_ABX,4},{M_ABX,4},{M_ABX,7},{M_ABX,7},
    /* $80 */ {M_IMM,2},{M_IZX,6},{M_IMM,2},{M_IZX,6},{M_ZP,3},{M_ZP,3},{M_ZP,3},{M_ZP,3},
    /* $88 */ {M_IMP,2},{M_IMM,2},{M_IMP,2},{M_IMP,2},{M_ABS,4},{M_ABS,4},{M_ABS,4},{M_ABS,4},
    /* $90 */ {M_REL,2},{M_IZY,6},{M_IMP,2},{M_IMP,2},{M_ZPX,4},{M_ZPX,4},{M_ZPY,4},{M_ZPY,4},
    /* $98 */ {M_IMP,2},{M_ABY,5},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ABX,5},{M_IMP,2},{M_IMP,2},
    /* $A0 */ {M_IMM,2},{M_IZX,6},{M_IMM,2},{M_IZX,6},{M_ZP,3},{M_ZP,3},{M_ZP,3},{M_ZP,3},
    /* $A8 */ {M_IMP,2},{M_IMM,2},{M_IMP,2},{M_IMP,2},{M_ABS,4},{M_ABS,4},{M_ABS,4},{M_ABS,4},
    /* $B0 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IZY,5},{M_ZPX,4},{M_ZPX,4},{M_ZPY,4},{M_ZPY,4},
    /* $B8 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_IMP,2},{M_ABX,4},{M_ABX,4},{M_ABY,4},{M_ABY,4},
    /* $C0 */ {M_IMM,2},{M_IZX,6},{M_IMM,2},{M_IZX,8},{M_ZP,3},{M_ZP,3},{M_ZP,5},{M_ZP,5},
    /* $C8 */ {M_IMP,2},{M_IMM,2},{M_IMP,2},{M_IMM,2},{M_ABS,4},{M_ABS,4},{M_ABS,6},{M_ABS,6},
    /* $D0 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IZY,8},{M_ZPX,4},{M_ZPX,4},{M_ZPX,6},{M_ZPX,6},
    /* $D8 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_ABY,7},{M_ABX,4},{M_ABX,4},{M_ABX,7},{M_ABX,7},
    /* $E0 */ {M_IMM,2},{M_IZX,6},{M_IMM,2},{M_IZX,8},{M_ZP,3},{M_ZP,3},{M_ZP,5},{M_ZP,5},
    /* $E8 */ {M_IMP,2},{M_IMM,2},{M_IMP,2},{M_IMM,2},{M_ABS,4},{M_ABS,4},{M_ABS,6},{M_ABS,6},
    /* $F0 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IZY,8},{M_ZPX,4},{M_ZPX,4},{M_ZPX,6},{M_ZPX,6},
    /* $F8 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_ABY,7},{M_ABX,4},{M_ABX,4},{M_ABX,7},{M_ABX,7}
};

/*
 * Mnemonics of the official set plus the undocumented ones the
 * emulator implements; "???" marks the opcodes executed as NOPs.
 * The order matches OPS row by row.
 */
const char* const OPNAMES[256] = {
    /* $00 */ "BRK","ORA","???","SLO","NOP","ORA","ASL","SLO",
    /* $08 */ "PHP","ORA","ASL","ANC","NOP","ORA","ASL","SLO",
    /* $10 */ "BPL","ORA","???","SLO","NOP","ORA","ASL","SLO",
    /* $18 */ "CLC","ORA","NOP","SLO","NOP","ORA","ASL","SLO",
    /* $20 */ "JSR","AND","???","RLA","BIT","AND","ROL","RLA",
    /* $28 */ "PLP","AND","ROL","ANC","BIT","AND","ROL","RLA",
    /* $30 */ "BMI","AND","???","RLA","NOP","AND","ROL","RLA",
    /* $38 */ "SEC","AND","NOP","RLA","NOP","AND","ROL","RLA",
    /* $40 */ "RTI","EOR","???","SRE","NOP","EOR","LSR","SRE",
    /* $48 */ "PHA","EOR","LSR","ALR","JMP","EOR","LSR","SRE",
    /* $50 */ "BVC","EOR","???","SRE","NOP","EOR","LSR","SRE",
    /* $58 */ "CLI","EOR","NOP","SRE","NOP","EOR","LSR","SRE",
    /* $60 */ "RTS","ADC","???","RRA","NOP","ADC","ROR","RRA",
    /* $68 */ "PLA","ADC","ROR","ARR","JMP","ADC","ROR","RRA",
    /* $70 */ "BVS","ADC","???","RRA","NOP","ADC","ROR","RRA",
    /* $78 */ "SEI","ADC","NOP","RRA","NOP","ADC","ROR","RRA",
    /* $80 */ "NOP","STA","NOP","SAX","STY","STA","STX","SAX",
    /* $88 */ "DEY","NOP","TXA","???","STY","STA","STX","SAX",
    /* $90 */ "BCC","STA","???","???","STY","STA","STX","SAX",
    /* $98 */ "TYA","STA","TXS","???","???","STA","???","???",
    /* $A0 */ "LDY","LDA","LDX","LAX","LDY","LDA","LDX","LAX",
    /* $A8 */ "TAY","LDA","TAX","???","LDY","LDA","LDX","LAX",
    /* $B0 */ "BCS","LDA","???","LAX","LDY","LDA","LDX","LAX",
    /* $B8 */ "CLV","LDA","TSX","???","LDY","LDA","LDX","LAX",
    /* $C0 */ "CPY","CMP","NOP","DCP","CPY","CMP","DEC","DCP",
    /* $C8 */ "INY","CMP","DEX","SBX","CPY","CMP","DEC","DCP",
    /* $D0 */ "BNE","CMP","???","DCP","NOP","CMP","DEC","DCP",
    /* $D8 */ "CLD","CMP","NOP","DCP","NOP","CMP","DEC","DCP",
    /* $E0 */ "CPX","SBC","NOP","ISC","CPX","SBC","INC","ISC",
    /* $E8 */ "INX","SBC","NOP","SBC","CPX","SBC","INC","ISC",
    /* $F0 */ "BEQ","SBC","???","ISC","NOP","SBC","INC","ISC",
    /* $F8 */ "SED","SBC","NOP","ISC","NOP","SBC","INC","ISC"
};

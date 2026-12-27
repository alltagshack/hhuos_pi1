#include "c64/Opcodes.hpp"

/*
 * The mode and cycle rows are the table that used to live in
 * Cpu6510.cpp, moved here unchanged so that the disassembler sees
 * exactly the instructions the CPU executes.
 */
const Op OPS[256] = {
    /* $00 */ {M_IMP,7},{M_IZX,6},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ZP,3},{M_ZP,5},{M_IMP,2},
    /* $08 */ {M_IMP,3},{M_IMM,2},{M_ACC,2},{M_IMP,2},{M_IMP,2},{M_ABS,4},{M_ABS,6},{M_IMP,2},
    /* $10 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ZPX,4},{M_ZPX,6},{M_IMP,2},
    /* $18 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ABX,4},{M_ABX,7},{M_IMP,2},
    /* $20 */ {M_ABS,6},{M_IZX,6},{M_IMP,2},{M_IMP,2},{M_ZP,3},{M_ZP,3},{M_ZP,5},{M_IMP,2},
    /* $28 */ {M_IMP,4},{M_IMM,2},{M_ACC,2},{M_IMP,2},{M_ABS,4},{M_ABS,4},{M_ABS,6},{M_IMP,2},
    /* $30 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ZPX,4},{M_ZPX,6},{M_IMP,2},
    /* $38 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ABX,4},{M_ABX,7},{M_IMP,2},
    /* $40 */ {M_IMP,6},{M_IZX,6},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ZP,3},{M_ZP,5},{M_IMP,2},
    /* $48 */ {M_IMP,3},{M_IMM,2},{M_ACC,2},{M_IMP,2},{M_ABS,3},{M_ABS,4},{M_ABS,6},{M_IMP,2},
    /* $50 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ZPX,4},{M_ZPX,6},{M_IMP,2},
    /* $58 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ABX,4},{M_ABX,7},{M_IMP,2},
    /* $60 */ {M_IMP,6},{M_IZX,6},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ZP,3},{M_ZP,5},{M_IMP,2},
    /* $68 */ {M_IMP,4},{M_IMM,2},{M_ACC,2},{M_IMP,2},{M_IND,5},{M_ABS,4},{M_ABS,6},{M_IMP,2},
    /* $70 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ZPX,4},{M_ZPX,6},{M_IMP,2},
    /* $78 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ABX,4},{M_ABX,7},{M_IMP,2},
    /* $80 */ {M_IMP,2},{M_IZX,6},{M_IMP,2},{M_IMP,2},{M_ZP,3},{M_ZP,3},{M_ZP,3},{M_IMP,2},
    /* $88 */ {M_IMP,2},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ABS,4},{M_ABS,4},{M_ABS,4},{M_IMP,2},
    /* $90 */ {M_REL,2},{M_IZY,6},{M_IMP,2},{M_IMP,2},{M_ZPX,4},{M_ZPX,4},{M_ZPY,4},{M_IMP,2},
    /* $98 */ {M_IMP,2},{M_ABY,5},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ABX,5},{M_IMP,2},{M_IMP,2},
    /* $A0 */ {M_IMM,2},{M_IZX,6},{M_IMM,2},{M_IMP,2},{M_ZP,3},{M_ZP,3},{M_ZP,3},{M_IMP,2},
    /* $A8 */ {M_IMP,2},{M_IMM,2},{M_IMP,2},{M_IMP,2},{M_ABS,4},{M_ABS,4},{M_ABS,4},{M_IMP,2},
    /* $B0 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IMP,2},{M_ZPX,4},{M_ZPX,4},{M_ZPY,4},{M_IMP,2},
    /* $B8 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_IMP,2},{M_ABX,4},{M_ABX,4},{M_ABY,4},{M_IMP,2},
    /* $C0 */ {M_IMM,2},{M_IZX,6},{M_IMP,2},{M_IMP,2},{M_ZP,3},{M_ZP,3},{M_ZP,5},{M_IMP,2},
    /* $C8 */ {M_IMP,2},{M_IMM,2},{M_IMP,2},{M_IMP,2},{M_ABS,4},{M_ABS,4},{M_ABS,6},{M_IMP,2},
    /* $D0 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ZPX,4},{M_ZPX,6},{M_IMP,2},
    /* $D8 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ABX,4},{M_ABX,7},{M_IMP,2},
    /* $E0 */ {M_IMM,2},{M_IZX,6},{M_IMP,2},{M_IMP,2},{M_ZP,3},{M_ZP,3},{M_ZP,5},{M_IMP,2},
    /* $E8 */ {M_IMP,2},{M_IMM,2},{M_IMP,2},{M_IMP,2},{M_ABS,4},{M_ABS,4},{M_ABS,6},{M_IMP,2},
    /* $F0 */ {M_REL,2},{M_IZY,5},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ZPX,4},{M_ZPX,6},{M_IMP,2},
    /* $F8 */ {M_IMP,2},{M_ABY,4},{M_IMP,2},{M_IMP,2},{M_IMP,2},{M_ABX,4},{M_ABX,7},{M_IMP,2}
};

/*
 * Mnemonics of the official 6502 set; "???" marks the opcodes the
 * emulator executes as NOPs. The order matches OPS row by row.
 */
const char* const OPNAMES[256] = {
    /* $00 */ "BRK","ORA","???","???","???","ORA","ASL","???",
    /* $08 */ "PHP","ORA","ASL","???","???","ORA","ASL","???",
    /* $10 */ "BPL","ORA","???","???","???","ORA","ASL","???",
    /* $18 */ "CLC","ORA","???","???","???","ORA","ASL","???",
    /* $20 */ "JSR","AND","???","???","BIT","AND","ROL","???",
    /* $28 */ "PLP","AND","ROL","???","BIT","AND","ROL","???",
    /* $30 */ "BMI","AND","???","???","???","AND","ROL","???",
    /* $38 */ "SEC","AND","???","???","???","AND","ROL","???",
    /* $40 */ "RTI","EOR","???","???","???","EOR","LSR","???",
    /* $48 */ "PHA","EOR","LSR","???","JMP","EOR","LSR","???",
    /* $50 */ "BVC","EOR","???","???","???","EOR","LSR","???",
    /* $58 */ "CLI","EOR","???","???","???","EOR","LSR","???",
    /* $60 */ "RTS","ADC","???","???","???","ADC","ROR","???",
    /* $68 */ "PLA","ADC","ROR","???","JMP","ADC","ROR","???",
    /* $70 */ "BVS","ADC","???","???","???","ADC","ROR","???",
    /* $78 */ "SEI","ADC","???","???","???","ADC","ROR","???",
    /* $80 */ "???","STA","???","???","STY","STA","STX","???",
    /* $88 */ "DEY","???","TXA","???","STY","STA","STX","???",
    /* $90 */ "BCC","STA","???","???","STY","STA","STX","???",
    /* $98 */ "TYA","STA","TXS","???","???","STA","???","???",
    /* $A0 */ "LDY","LDA","LDX","???","LDY","LDA","LDX","???",
    /* $A8 */ "TAY","LDA","TAX","???","LDY","LDA","LDX","???",
    /* $B0 */ "BCS","LDA","???","???","LDY","LDA","LDX","???",
    /* $B8 */ "CLV","LDA","TSX","???","LDY","LDA","LDX","???",
    /* $C0 */ "CPY","CMP","???","???","CPY","CMP","DEC","???",
    /* $C8 */ "INY","CMP","DEX","???","CPY","CMP","DEC","???",
    /* $D0 */ "BNE","CMP","???","???","???","CMP","DEC","???",
    /* $D8 */ "CLD","CMP","???","???","???","CMP","DEC","???",
    /* $E0 */ "CPX","SBC","???","???","CPX","SBC","INC","???",
    /* $E8 */ "INX","SBC","NOP","???","CPX","SBC","INC","???",
    /* $F0 */ "BEQ","SBC","???","???","???","SBC","INC","???",
    /* $F8 */ "SED","SBC","???","???","???","SBC","INC","???"
};

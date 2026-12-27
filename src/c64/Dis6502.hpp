#pragma once

#include <stdint.h>

/*
 * Disassembler for the C64's 6510.
 *
 * One call formats a single instruction into a caller provided buffer
 * and returns its length, so the caller can walk through memory at its
 * own pace. There is no dependency on the kernel or on libc: the same
 * code runs in the Bluescreen, in the shell and in the host side unit
 * test (tests/dis6502_test.cpp).
 *
 * The instruction lengths come from the shared opcode table
 * (Opcodes.hpp), so the disassembler steps exactly like the CPU does.
 */
namespace Dis6502 {

/// Supplies the byte at addr; ctx is passed through unchanged.
typedef uint8_t (*Reader)(void* ctx, uint16_t addr);

/// Size of the buffer line() needs, including the string terminator.
const unsigned LINE_MAX = 40;

/**
 * Disassemble the instruction at addr.
 *
 * The line has the form "fce7: 20 02 fd JSR $fd02": address, raw
 * bytes in a fixed column, mnemonic and operand. Unused opcodes show
 * up as "???".
 *
 * @param out  buffer of at least LINE_MAX characters
 * @return the length of the instruction in bytes (1 to 3)
 */
unsigned line(uint16_t addr, Reader read, void* ctx, char* out);

}

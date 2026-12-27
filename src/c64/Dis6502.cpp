#include "c64/Dis6502.hpp"

#include "c64/Opcodes.hpp"

namespace {

void put(char* out, int& pos, char c)
{
    out[pos++] = c;
}

void put(char* out, int& pos, const char* s)
{
    while (*s != '\0') {
        out[pos++] = *s++;
    }
}

/// Lowercase hex, zero padded to a fixed number of digits.
void hex(char* out, int& pos, unsigned value, int digits)
{
    for (int i = digits - 1; i >= 0; --i) {
        const unsigned nibble = (value >> (4 * i)) & 0x0f;
        out[pos++] = static_cast<char>(nibble < 10 ? '0' + nibble
                                                   : 'a' + nibble - 10);
    }
}

} // namespace

unsigned Dis6502::line(uint16_t addr, Reader read, void* ctx, char* out)
{
    const uint8_t op = read(ctx, addr);
    const uint8_t mode = OPS[op].mode;
    const unsigned len = opLength(mode);

    int pos = 0;
    hex(out, pos, addr, 4);
    put(out, pos, ':');
    put(out, pos, ' ');

    /* raw bytes in a fixed field of three times three characters, so
     * the mnemonics of all lines line up */
    for (unsigned i = 0; i < 3; ++i) {
        if (i < len) {
            hex(out, pos, read(ctx, static_cast<uint16_t>(addr + i)), 2);
        } else {
            put(out, pos, ' ');
            put(out, pos, ' ');
        }
        put(out, pos, ' ');
    }

    put(out, pos, OPNAMES[op]);

    const uint8_t lo = read(ctx, static_cast<uint16_t>(addr + 1));
    const uint8_t hi = read(ctx, static_cast<uint16_t>(addr + 2));

    /* every mnemonic in the table has three characters, so the operand
     * always starts at the same column */
    switch (mode) {
    case M_ACC:
        put(out, pos, ' ');
        put(out, pos, 'A');
        break;
    case M_IMM:
        put(out, pos, ' ');
        put(out, pos, '#');
        put(out, pos, '$');
        hex(out, pos, lo, 2);
        break;
    case M_ZP:
        put(out, pos, ' ');
        put(out, pos, '$');
        hex(out, pos, lo, 2);
        break;
    case M_ZPX:
        put(out, pos, ' ');
        put(out, pos, '$');
        hex(out, pos, lo, 2);
        put(out, pos, ',');
        put(out, pos, 'X');
        break;
    case M_ZPY:
        put(out, pos, ' ');
        put(out, pos, '$');
        hex(out, pos, lo, 2);
        put(out, pos, ',');
        put(out, pos, 'Y');
        break;
    case M_ABS:
        put(out, pos, ' ');
        put(out, pos, '$');
        hex(out, pos, static_cast<unsigned>(lo) | (hi << 8), 4);
        break;
    case M_ABX:
        put(out, pos, ' ');
        put(out, pos, '$');
        hex(out, pos, static_cast<unsigned>(lo) | (hi << 8), 4);
        put(out, pos, ',');
        put(out, pos, 'X');
        break;
    case M_ABY:
        put(out, pos, ' ');
        put(out, pos, '$');
        hex(out, pos, static_cast<unsigned>(lo) | (hi << 8), 4);
        put(out, pos, ',');
        put(out, pos, 'Y');
        break;
    case M_IND:
        put(out, pos, ' ');
        put(out, pos, '(');
        put(out, pos, '$');
        hex(out, pos, static_cast<unsigned>(lo) | (hi << 8), 4);
        put(out, pos, ')');
        break;
    case M_IZX:
        put(out, pos, ' ');
        put(out, pos, '(');
        put(out, pos, '$');
        hex(out, pos, lo, 2);
        put(out, pos, ',');
        put(out, pos, 'X');
        put(out, pos, ')');
        break;
    case M_IZY:
        put(out, pos, ' ');
        put(out, pos, '(');
        put(out, pos, '$');
        hex(out, pos, lo, 2);
        put(out, pos, ')');
        put(out, pos, ',');
        put(out, pos, 'Y');
        break;
    case M_REL: {
        /* the target is relative to the address behind the instruction */
        const int16_t offset = static_cast<int8_t>(lo);
        const uint16_t target =
            static_cast<uint16_t>(addr + 2 + offset);
        put(out, pos, ' ');
        put(out, pos, '$');
        hex(out, pos, target, 4);
        break;
    }
    case M_IMP:
    default:
        /* no operand */
        break;
    }

    out[pos] = '\0';
    return len;
}

#include "c64/Keymap.hpp"

/*
 * The bindings of the serial input to the 8x8 matrix of the C64
 * keyboard, row by row as the keys stand in the machine:
 *
 *   row 0: DEL    RETURN CRSR>  F7     F1     F3     F5     CRSRv
 *   row 1: 3      W      A      4      Z      S      E      LSHIFT
 *   row 2: 5      R      D      6      C      F      T      X
 *   row 3: 7      Y      G      8      B      H      U      V
 *   row 4: 9      I      J      0      M      K      O      N
 *   row 5: +      P      L      -      .      :      @      ,
 *   row 6: pound  *      ;      HOME   RSHIFT =      up     /
 *   row 7: 1      left   CTRL   2      SPACE  C=     Q      STOP
 *
 * The KERNAL decodes the matrix with its tables at $EB81 (plain)
 * and $EBC2 (with shift); the host test compares every entry below
 * against those tables of the real ROM, a wrong row, column or
 * shift flag fails there.
 *
 * Characters the machine has no key for (backslash, circumflex,
 * underscore, backtick, braces, pipe, tilde) return false from
 * find(); tilde never gets here, Shell::toC64() uses two of them
 * to give the keyboard back to the shell.
 */
namespace {

struct Binding {
    char c;
    uint8_t row;
    uint8_t col;
    bool shift;
};

const Binding BINDINGS[] = {
    /* letters */
    {'A', 1, 2, false}, {'B', 3, 4, false}, {'C', 2, 4, false},
    {'D', 2, 2, false}, {'E', 1, 6, false}, {'F', 2, 5, false},
    {'G', 3, 2, false}, {'H', 3, 5, false}, {'I', 4, 1, false},
    {'J', 4, 2, false}, {'K', 4, 5, false}, {'L', 5, 2, false},
    {'M', 4, 4, false}, {'N', 4, 7, false}, {'O', 4, 6, false},
    {'P', 5, 1, false}, {'Q', 7, 6, false}, {'R', 2, 1, false},
    {'S', 1, 5, false}, {'T', 2, 6, false}, {'U', 3, 6, false},
    {'V', 3, 7, false}, {'W', 1, 1, false}, {'X', 2, 7, false},
    {'Y', 3, 1, false}, {'Z', 1, 4, false},

    /* digits and the punctuation on the keys themselves */
    {'0', 4, 3, false}, {'1', 7, 0, false}, {'2', 7, 3, false},
    {'3', 1, 0, false}, {'4', 1, 3, false}, {'5', 2, 0, false},
    {'6', 2, 3, false}, {'7', 3, 0, false}, {'8', 3, 3, false},
    {'9', 4, 0, false},
    {' ', 7, 4, false}, {'.', 5, 4, false}, {',', 5, 7, false},
    {':', 5, 5, false}, {';', 6, 2, false}, {'-', 5, 3, false},
    {'+', 5, 0, false}, {'*', 6, 1, false}, {'/', 6, 7, false},
    {'=', 6, 5, false}, {'@', 5, 6, false},

    /* shift + key */
    {'!', 7, 0, true},  {'"', 7, 3, true},  {'#', 1, 0, true},
    {'$', 1, 3, true},  {'%', 2, 0, true},  {'&', 2, 3, true},
    {'\'', 3, 0, true}, {'(', 3, 3, true},  {')', 4, 0, true},
    {'?', 6, 7, true},  {'<', 5, 7, true},  {'>', 5, 4, true},
    {'[', 5, 5, true},  {']', 6, 2, true},
};

} // namespace

bool Keymap::find(char c, KeyPos& pos)
{
    if (c >= 'a' && c <= 'z') {
        c = static_cast<char>(c - 'a' + 'A');
    }
    if (c == '\n' || c == '\r') {
        pos = {0, 1, false}; // RETURN
        return true;
    }
    if (c == 0x7f || c == 0x08) {
        pos = {0, 0, false}; // DEL
        return true;
    }
    if (c == 0x03) {
        pos = {7, 7, false}; // RUN/STOP, the break key of the terminal
        return true;
    }
    for (const Binding& b : BINDINGS) {
        if (b.c == c) {
            pos = {b.row, b.col, b.shift};
            return true;
        }
    }
    return false;
}

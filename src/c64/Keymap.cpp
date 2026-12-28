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

namespace {

/*
 * The escape sequences the terminals send for the keys the C64 has
 * but the serial line cannot carry as a single byte. The even
 * function keys are shift + the key of the pair on the real machine,
 * KeyPos::shift says so and C64::keyboard() holds LSHIFT down with
 * the press.
 */
struct SeqBinding {
    const char* seq;
    uint8_t len;
    uint8_t row;
    uint8_t col;
    bool shift;
};

const SeqBinding SEQ_BINDINGS[] = {
    /* cursor keys: the machine has only down/right, shift flips them */
    {"\x1b[A",    3, 0, 7, true },  /* up    = SHIFT + CRSR down */
    {"\x1b[B",    3, 0, 7, false},  /* down  = CRSR down */
    {"\x1b[C",    3, 0, 2, false},  /* right = CRSR right */
    {"\x1b[D",    3, 0, 2, true },  /* left  = SHIFT + CRSR right */

    /* xterm style F1-F8, and the SS3 form some terminals use for F1-F4 */
    {"\x1b[11~",  5, 0, 4, false},  /* F1 */
    {"\x1b[12~",  5, 0, 4, true },  /* F2 */
    {"\x1b[13~",  5, 0, 5, false},  /* F3 */
    {"\x1b[14~",  5, 0, 5, true },  /* F4 */
    {"\x1b[15~",  5, 0, 6, false},  /* F5 */
    {"\x1b[16~",  5, 0, 6, true },  /* F6 */
    {"\x1b[17~",  5, 0, 3, false},  /* F7 */
    {"\x1b[18~",  5, 0, 3, true },  /* F8 */
    {"\x1bOP",    3, 0, 4, false},  /* F1 */
    {"\x1bOQ",    3, 0, 4, true },  /* F2 */
    {"\x1bOR",    3, 0, 5, false},  /* F3 */
    {"\x1bOS",    3, 0, 5, true },  /* F4 */

    /* editing keys, two spellings each */
    {"\x1b[H",    3, 6, 3, false},  /* HOME */
    {"\x1b[1~",   4, 6, 3, false},  /* HOME */
    {"\x1b[7~",   4, 6, 3, false},  /* HOME */
    {"\x1b[2~",   4, 0, 0, true },  /* INST = SHIFT + DEL */
    {"\x1b[3~",   4, 0, 0, false},  /* DEL */
};

} // namespace

bool Keymap::findSequence(const char* seq, uint8_t len, KeyPos& pos)
{
    for (const SeqBinding& b : SEQ_BINDINGS) {
        if (b.len != len) {
            continue;
        }
        bool same = true;
        for (uint8_t i = 0; i < len; ++i) {
            if (b.seq[i] != seq[i]) {
                same = false;
                break;
            }
        }
        if (same) {
            pos = {b.row, b.col, b.shift};
            return true;
        }
    }
    return false;
}

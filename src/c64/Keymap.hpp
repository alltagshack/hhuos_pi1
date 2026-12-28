#pragma once

#include <stdint.h>

/// One position in the 8x8 keyboard matrix of the C64.
struct KeyPos {
    uint8_t row;
    uint8_t col;
    bool shift; ///< the key has to be pressed with the shift key
};

/*
 * The serial input as key presses of the emulated machine.
 *
 * The shell forwards every keystroke to C64::type() while the C64
 * has the keyboard; find() tells which key of the matrix produces
 * the character, so the machine sees exactly what a real keyboard
 * would send to CIA1.
 */
class Keymap {
public:
    /**
     * Map a character of the serial input to the matrix position
     * whose key press makes the KERNAL print it.
     * Lower case letters use the same key as upper case: the
     * standard character set of the machine shows them in upper
     * case anyway.
     * @return false when the machine has no key for the character.
     */
    static bool find(char c, KeyPos& pos);

    /**
     * Map an escape sequence of the terminal (arrows, function keys,
     * home, insert, delete) to the matrix position of the C64 key it
     * stands for: ESC[A..D are the cursor keys, ESC[11~..18~ the
     * function keys F1-F8 (the even ones are shift + key on the
     * machine), ESC[H and ESC[1~ HOME, ESC[2~ INST and ESC[3~ DEL.
     * @param seq the complete sequence including the leading ESC.
     * @return false when the machine has no key for the sequence.
     */
    static bool findSequence(const char* seq, uint8_t len, KeyPos& pos);
};

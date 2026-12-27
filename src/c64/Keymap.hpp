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
};

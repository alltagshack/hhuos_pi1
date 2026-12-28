#pragma once

#include <stdint.h>

/*
 * MOS 6526 CIA.
 *
 * Both chips are this one class; the only difference is the interrupt
 * line: CIA1 asks for the IRQ, CIA2 asks for the NMI.
 *
 * Implemented are the two I/O ports, timer A and timer B with their
 * latch/counter/run-mode control and the interrupt control register
 * and the keyboard matrix on port B (M4). The time of day clock and
 * the serial shift register are stubs.
 */
class Cia {
public:
    Cia();

    uint8_t read(uint8_t reg);
    void write(uint8_t reg, uint8_t value);

    /// Advance both timers by phi2 cycles.
    void tick(unsigned cycles);

    /// The request line, asserted as long as a masked event is set.
    bool irq() const { return (_status & _mask) != 0; }

    /// The level of port A, used by CIA2 to select the VIC bank.
    uint8_t portA() const { return pins(_outA, _ddrA); }

    /**
     * One key of the 8x8 keyboard matrix: pressed (down) or released.
     * A pressed key connects its column to the row that port A selects,
     * so reading port B gives a 0 bit in that column.
     */
    void key(uint8_t row, uint8_t col, bool down);

    /**
     * The state of a control port joystick, bit 0-4 = up, down,
     * left, right, fire, 1 = pressed. Port 2 reads on port A bits
     * 0-4 ($DC00), port 1 on port B bits 0-4 ($DC01) - the lines
     * the keyboard matrix shares, so a port 1 stick reads as phantom
     * key presses during a scan, exactly like on the real machine.
     * Called from the frame loop only.
     */
    void joystick(uint8_t port, uint8_t bits);

private:
    struct Timer {
        uint16_t latch;
        uint16_t counter;
        bool running;
        bool oneShot;
    };

    /// Count one cycle of the timer, control is its run-mode register.
    void count(Timer& timer, uint8_t bit, uint8_t& control);
    void setStatus(uint8_t bit) { _status = static_cast<uint8_t>(_status | bit); }
    static uint8_t pins(uint8_t out, uint8_t ddr);

    uint8_t _outA;
    uint8_t _outB;
    uint8_t _ddrA;
    uint8_t _ddrB;
    uint8_t _keys[8]; ///< Pressed keys per matrix row (bit = column).
    uint8_t _joyA;    ///< control port 2 on PA0-4, 1 = pressed
    uint8_t _joyB;    ///< control port 1 on PB0-4, 1 = pressed
    Timer _ta;
    Timer _tb;
    uint8_t _controlA;
    uint8_t _controlB;
    uint8_t _mask;   ///< Enabled interrupt sources (bits 0-4).
    uint8_t _status; ///< Occurred interrupt sources (bits 0-6).
};

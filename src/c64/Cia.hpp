#pragma once

#include <stdint.h>

/*
 * MOS 6526 CIA.
 *
 * Both chips are this one class; the only difference is the interrupt
 * line: CIA1 asks for the IRQ, CIA2 asks for the NMI.
 *
 * Implemented are the two I/O ports, timer A and timer B with their
 * latch/counter/start/one-shot control and the interrupt control
 * register. The time of day clock and the serial shift register are
 * stubs, the keyboard matrix arrives at port B of CIA1 (M4).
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

private:
    struct Timer {
        uint16_t latch;
        uint16_t counter;
        bool running;
        bool oneShot;
    };

    void count(Timer& timer, uint8_t bit);
    void setStatus(uint8_t bit) { _status = static_cast<uint8_t>(_status | bit); }
    static uint8_t pins(uint8_t out, uint8_t ddr);

    uint8_t _outA;
    uint8_t _outB;
    uint8_t _ddrA;
    uint8_t _ddrB;
    Timer _ta;
    Timer _tb;
    uint8_t _controlA;
    uint8_t _controlB;
    uint8_t _mask;   ///< Enabled interrupt sources (bits 0-4).
    uint8_t _status; ///< Occurred interrupt sources (bits 0-6).
};

#pragma once

#include "threads/Thread.hpp"
#include "c64/Cpu6510.hpp"
#include "c64/Cia.hpp"
#include "c64/Dis6502.hpp"
#include "c64/Keymap.hpp"
#include "c64/Memory.hpp"
#include "c64/Screen.hpp"
#include "c64/Vic.hpp"

/*
 * One emulated C64, driven as a normal kernel thread.
 *
 * One turn of the main loop runs a whole PAL frame of the CPU and then
 * lets Screen put the picture into the Pi framebuffer. The IRQ line is
 * fed by CIA1 and the raster interrupt, the NMI line by CIA2.
 *
 * The keystrokes queued by type() are pressed into the keyboard matrix
 * of CIA1 in the same loop, so the KERNAL reads them like the keys of
 * a real machine.
 *
 * The frame is paced with the system timer so that the machine keeps
 * its one million cycles per second; without it the emulator would run
 * as fast as the ARM allows and redraw the screen thousands of times
 * per second.
 */
class C64 : public Thread {
public:
    C64();

    char* name() { return "C64"; }
    void main();

    /// Let main() return at the next frame boundary.
    void stop() { _run = false; _active = nullptr; }

    /*
     * Debugger access: the instance that is currently running is
     * reachable without a path through the shell, so the Bluescreen
     * can show the emulated machine even when it faults in kernel
     * context. stop() clears the pointer again.
     */
    static C64* active() { return _active; }

    /// CPU and memory of this instance, for the debugger.
    Cpu6510& cpu() { return _cpu; }
    Memory& memory() { return _mem; }

    /**
     * Queue a keystroke for the emulated keyboard. The input thread
     * calls this while the machine runs, the frame loop presses and
     * releases the key of the entry.
     * @return false when the machine has no key for the character.
     */
    bool type(char c);

    /// Reader callback of Dis6502 over the memory of this instance.
    static uint8_t disRead(void* ctx, uint16_t addr)
    {
        return static_cast<C64*>(ctx)->_mem.read(addr);
    }

private:
    static C64* _active;

    /// One PAL frame: 312 lines with 63 cycles each = 19656 us.
    static constexpr unsigned FRAME = 312 * 63;

    /*
     * The key queue: the input thread writes it (Shell::toC64),
     * the frame loop presses one entry after the other. The KERNAL
     * scans the matrix in its IRQ about 60 times per second and
     * wants to see a change twice, so a key stays down for 4 frames
     * (~80 ms) and is released for 2 frames before the next one;
     * without the pause a repeated letter would look like one long
     * key press and get lost.
     */
    static constexpr uint8_t HOLD = 4;   ///< frames a key is down
    static constexpr uint8_t GAP = 2;    ///< frames between two keys
    static constexpr uint8_t QLEN = 32;  ///< entries, a power of two
    static constexpr uint8_t LSHIFT_ROW = 1; ///< the shift key of
    static constexpr uint8_t LSHIFT_COL = 7; ///< KeyPos::shift

    Memory _mem;
    Vic _vic;
    Cia _cia1; ///< requests the IRQ
    Cia _cia2; ///< requests the NMI and selects the VIC bank
    Cpu6510 _cpu;
    Screen _screen;

    /// Written by the shell, read by the frame loop.
    volatile bool _run;

    KeyPos _q[QLEN];
    volatile uint8_t _qIn;  ///< next slot to write, input thread
    volatile uint8_t _qOut; ///< next slot to read, frame loop
    uint8_t _hold;          ///< frames left with the key down
    uint8_t _gap;           ///< frames left before the next key
    KeyPos _down;           ///< the key that is currently down

    /// Press and release the queued keys, called once per frame.
    void keyboard();
};

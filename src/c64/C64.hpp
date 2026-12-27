#pragma once

#include "threads/Thread.hpp"
#include "c64/Cpu6510.hpp"
#include "c64/Cia.hpp"
#include "c64/Dis6502.hpp"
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

    /// Reader callback of Dis6502 over the memory of this instance.
    static uint8_t disRead(void* ctx, uint16_t addr)
    {
        return static_cast<C64*>(ctx)->_mem.read(addr);
    }

private:
    static C64* _active;

    /// One PAL frame: 312 lines with 63 cycles each = 19656 us.
    static constexpr unsigned FRAME = 312 * 63;

    Memory _mem;
    Vic _vic;
    Cia _cia1; ///< requests the IRQ
    Cia _cia2; ///< requests the NMI and selects the VIC bank
    Cpu6510 _cpu;
    Screen _screen;

    /// Written by the shell, read by the frame loop.
    volatile bool _run;
};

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

    uint8_t cia2PortA() { return _cia2.portA(); }

    Vic& vic() { return _vic; }

    /**
     * Force a control port value for the next samples - a test hook
     * with the same effect as the "joy" monitor command of newer VICE.
     * The GPIO header has no joystick, so without this a game that
     * waits for fire would wait forever.  -1 keeps reading the port.
     */
    void joystick(int port, int value)
    {
        if (port >= 1 && port <= 2) {
            _joyForce[port - 1] = value;
        }
    }

    Screen& screen() { return _screen; }

    /**
     * Queue a keystroke for the emulated keyboard. The input thread
     * calls this while the machine runs, the frame loop presses and
     * releases the key of the entry.
     * @return false when the machine has no key for the character.
     */
    bool type(char c);

    /**
     * Queue a matrix position directly, for the escape sequences of
     * the terminal (see Keymap::findSequence). Same queue as type().
     */
    bool press(const KeyPos& pos);

    /*
     * Sticky modifiers for the serial input, which has no key up:
     * each call toggles the key held down in the matrix until it is
     * toggled again and returns the new state. CTRL is the modifier
     * of the color keys, C= the commodore key, SHIFT the modifier
     * of the graphics characters.
     */
    bool toggleCtrl();
    bool toggleCbm();
    bool toggleShift();

    /// Current sticky states, for the SHIFT+C= echo of the shell.
    bool shiftHeld() const { return _shiftHeld; }
    bool cbmHeld() const { return _cbmHeld; }

    /**
     * Pulse the RESTORE key. It is not part of the 8x8 matrix but
     * sits on the NMI line of the CPU (like on the real machine).
     */
    void restore();

    /// Frame statistics of the last complete second of wall time.
    struct Stats {
        unsigned fps;        ///< completed frames in that second
        unsigned irq;        ///< IRQ edges (jiffies) in that second
        unsigned workAvg;    ///< average frame work in microseconds
        unsigned workMax;    ///< longest frame work in microseconds
        unsigned lateAvg;    ///< average wait beyond the frame time
        unsigned lateMax;    ///< longest wait beyond the frame time
        unsigned overruns;   ///< frames whose work exceeded FRAME
        unsigned preempted;  ///< frames interrupted by a thread switch
        unsigned switches;   ///< scheduler switches in that second
        unsigned calls;      ///< svc calls (yields) in that second
        bool valid;          ///< a full second has been measured
    };

    /// Snapshot of the last complete measurement window.
    Stats stats() const { return _stats; }

    /**
     * Print the text screen of the machine (40x25) as plain text to
     * the console. The BASIC answers only exist on the C64 screen, so
     * the shell and the e2e test read them from here.
     */
    void screenDump();

    /// The screen as raw codes and color RAM in hex.
    void screenDumpHex();

    /**
     * Copy a PRG image into the memory of the machine: the first two
     * bytes are the little endian load address, the rest goes there -
     * what LOAD"...",8,1 does on the real machine. A program at $0801
     * gets its end at $2D/$2E as well, so RUN finds it. Returns the
     * load address, 0 when the image is too short or does not fit
     * into the 64 KiB. Load while the machine sits at READY, the
     * frame loop keeps running during the copy.
     */
    unsigned load(const uint8_t* prg, uint32_t size);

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
     * scans the matrix in its IRQ about 60 times per second (every
     * ~16.4 ms) and reads each row twice inside one scan. The matrix
     * is stable between two frames, because keyboard() only runs
     * outside the step loop. So two frames down guarantee two scans
     * that see the press and one frame of pause guarantees a scan
     * that sees the release - without it a repeated letter would
     * look like one long key press and get lost. 59 ms per
     * character instead of 118 ms.
     */
    static constexpr uint8_t HOLD = 2;   ///< frames a key is down
    static constexpr uint8_t GAP = 1;    ///< frames between two keys
    static constexpr uint8_t QLEN = 32;  ///< entries, a power of two
    static constexpr uint8_t LSHIFT_ROW = 1; ///< the shift key of
    static constexpr uint8_t LSHIFT_COL = 7; ///< KeyPos::shift
    static constexpr uint8_t CTRL_ROW = 7;   ///< the sticky keys of
    static constexpr uint8_t CTRL_COL = 2;   ///< the serial input
    static constexpr uint8_t CBM_ROW = 7;
    static constexpr uint8_t CBM_COL = 5;
    static constexpr uint8_t COMBO = 7;  ///< frames SHIFT+C= holds both

    Memory _mem;
    Vic _vic;
    int _joyForce[2] = { -1, -1 };  ///< forced control port value or -1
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

    bool _ctrlHeld;         ///< CTRL state, written by the input thread
    bool _cbmHeld;          ///< the C= key, same
    bool _shiftHeld;        ///< the SHIFT key, same
    bool _ctrlApplied;      ///< what the matrix currently has, frame loop
    bool _cbmApplied;
    bool _shiftApplied;
    uint8_t _combo;         ///< frames left with SHIFT+C= both down
    volatile uint8_t _restorePulse; ///< frames left with RESTORE on NMI

    /*
     * The window counters of the statistics: they run in main() and
     * are copied into _stats once per second of wall time.
     */
    Stats _stats;
    unsigned _winStart;     ///< system counter at the window start
    unsigned _winFrames;    ///< frames in the current window
    unsigned _winIrq;       ///< IRQ edges in the current window
    unsigned _winWorkSum;   ///< sum of the clean frame work (us)
    unsigned _winWorkMax;   ///< longest clean frame work (us)
    unsigned _winLateSum;   ///< sum of the wait beyond FRAME (us)
    unsigned _winLateMax;   ///< longest wait beyond FRAME (us)
    unsigned _winOverruns;  ///< clean frames with work > FRAME
    unsigned _winPreempted; ///< frames interrupted by a thread switch
    unsigned _winSwitches;  ///< Scheduler::switchCount at window start
    unsigned _winCalls;     ///< Calls::callCount at window start
    bool _irqLevel;         ///< IRQ line state of the previous step

    /// Press and release the queued keys, called once per frame.
    void keyboard();
};

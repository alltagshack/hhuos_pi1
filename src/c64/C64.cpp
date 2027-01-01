#include "c64/C64.hpp"

#include "devices/Joystick.hpp"
#include "devices/PIT.hpp"
#include "devices/VESA.hpp"
#include "exceptions/Calls.hpp"
#include "threads/Scheduler.hpp"

namespace {

/*
 * Screen code to console text. The uppercase set the BASIC editor
 * uses lives at 1-26 (A-Z), digits and punctuation are identical to
 * ASCII at 32-63. Bit 7 is the reverse flag of the cursor cell.
 */
char screenChar(uint8_t code)
{
    code = static_cast<uint8_t>(code & 0x7f);
    if (code == 0) {
        return '@';
    }
    if (code >= 1 && code <= 26) {
        return static_cast<char>('A' + code - 1);
    }
    if (code >= 0x20 && code <= 0x3f) {
        return static_cast<char>(code);
    }
    return '.'; /* lowercase and graphics cells */
}

void printHexByte(uint8_t v)
{
    static const char digits[] = "0123456789abcdef";
    VESA::me().print(digits[v >> 4]);
    VESA::me().print(digits[v & 0x0f]);
}

} // namespace

C64* C64::_active = nullptr;

C64::C64()
    : _cpu(_mem), _run(true), _qIn(0), _qOut(0), _hold(0), _gap(0),
      _ctrlHeld(false), _cbmHeld(false), _shiftHeld(false),
      _ctrlApplied(false), _cbmApplied(false), _shiftApplied(false),
      _combo(0),
      _restorePulse(0),
      _stats(), _winStart(0), _winFrames(0), _winIrq(0), _winWorkSum(0),
      _winWorkMax(0), _winLateSum(0), _winLateMax(0), _winOverruns(0),
      _winPreempted(0), _winSwitches(0), _winCalls(0), _irqLevel(false)
{
    _active = this;
    _mem.setDevices(&_cia1, &_cia2, &_vic);
}

bool C64::type(char c)
{
    KeyPos key;
    if (!Keymap::find(c, key)) {
        return false; /* the machine has no key for it */
    }
    return press(key);
}

bool C64::press(const KeyPos& key)
{
    const uint8_t next = static_cast<uint8_t>((_qIn + 1) & (QLEN - 1));
    if (next == _qOut) {
        return false; /* queue full, the input is faster than the keys */
    }
    _q[_qIn] = key;
    /* the queue entry must be visible before the index moves */
    asm volatile ("" ::: "memory");
    _qIn = next;
    return true;
}

bool C64::toggleCtrl()
{
    /*
     * Only the state is written here, the input thread is the single
     * writer; keyboard() in the frame loop presses or releases the
     * key when it sees the change. That keeps the matrix byte away
     * from two threads without a critical section.
     */
    _ctrlHeld = !_ctrlHeld;
    return _ctrlHeld;
}

bool C64::toggleCbm()
{
    _cbmHeld = !_cbmHeld;
    return _cbmHeld;
}

bool C64::toggleShift()
{
    _shiftHeld = !_shiftHeld;
    return _shiftHeld;
}

void C64::restore()
{
    /* One frame is enough: setNmi() edges on the false -> true change. */
    _restorePulse = 1;
}

void C64::keyboard()
{
    /*
     * The sticks are sampled once per frame, which doubles as their
     * debounce: micro switches bounce for less than 5 ms, the next
     * sample 20-50 ms later sees them stable. Port 2 grounds the
     * column lines of CIA1 port A, port 1 the row sense lines of
     * port B - like on the real machine, where port 1 can therefore
     * read as phantom key presses (the reason the games use port 2).
     */
    _cia1.joystick(1, _joyForce[0] >= 0
                          ? static_cast<uint8_t>(_joyForce[0])
                          : Joystick::read(1));
    _cia1.joystick(2, _joyForce[1] >= 0
                          ? static_cast<uint8_t>(_joyForce[1])
                          : Joystick::read(2));

    /*
     * SHIFT+C= switches the character set on the real machine. Both
     * stickies drop again after COMBO frames: the KERNAL sees the
     * combination for several scans (the switch happens on the first
     * one), a queued letter still comes down with both modifiers -
     * the second set - and afterwards nothing is held that could
     * flip the set back and forth. This writes _shiftHeld/_cbmHeld
     * as well; a sticky byte of the input thread landing inside the
     * window races on a plain bool, both outcomes are consistent
     * states (see toggleCtrl()).
     */
    if (_combo > 0) {
        if (--_combo == 0) {
            _shiftHeld = false;
            _cbmHeld = false;
        }
    } else if (_shiftHeld && _cbmHeld) {
        _combo = COMBO;
    }

    /* The sticky modifiers of the serial input, applied here. */
    if (_ctrlApplied != _ctrlHeld) {
        _ctrlApplied = _ctrlHeld;
        _cia1.key(CTRL_ROW, CTRL_COL, _ctrlApplied);
    }
    if (_cbmApplied != _cbmHeld) {
        _cbmApplied = _cbmHeld;
        _cia1.key(CBM_ROW, CBM_COL, _cbmApplied);
    }
    if (_shiftApplied != _shiftHeld) {
        _shiftApplied = _shiftHeld;
        _cia1.key(LSHIFT_ROW, LSHIFT_COL, _shiftApplied);
    }

    if (_hold > 0) {
        if (--_hold == 0) {
            _cia1.key(_down.row, _down.col, false);
            /*
             * F1-F8 and the cursor keys bring their own shift. It may
             * be the sticky one of the serial input, which stays held
             * until it is toggled off - releasing it here would
             * silently drop the sticky state out of the matrix.
             */
            if (_down.shift && !_shiftHeld) {
                _cia1.key(LSHIFT_ROW, LSHIFT_COL, false);
            }
            _gap = GAP;
        }
        return;
    }
    if (_gap > 0) {
        --_gap;
        return;
    }
    if (_qIn == _qOut) {
        return;
    }
    /* the index must be read before the entry it points to */
    asm volatile ("" ::: "memory");
    _down = _q[_qOut];
    _qOut = static_cast<uint8_t>((_qOut + 1) & (QLEN - 1));

    _cia1.key(_down.row, _down.col, true);
    if (_down.shift) {
        _cia1.key(LSHIFT_ROW, LSHIFT_COL, true);
    }
    _hold = HOLD;
}

void C64::main()
{
    _cpu.reset();
    _winStart = PIT::me()->counter();
    _winSwitches = Scheduler::switchCount;
    _winCalls = Calls::callCount;

    while (_run) {
        const unsigned start = PIT::me()->counter();
        const unsigned long sw = _switches;

        keyboard();

        int left = static_cast<int>(FRAME);
        while (left > 0) {
            const unsigned used = _cpu.step();
            _cia1.tick(used);
            _cia2.tick(used);
            _vic.tick(used);
            _mem.sidTick(used);
            const bool irq = _cia1.irq() || _vic.irq();
            _cpu.setIrq(irq);
            if (irq && !_irqLevel) {
                ++_winIrq; /* a jiffy: the KERNAL handler runs */
            }
            _irqLevel = irq;
            /* RESTORE is a separate NMI line, not a matrix key. */
            _cpu.setNmi(_cia2.irq() || _restorePulse > 0);
            if (_restorePulse > 0) {
                --_restorePulse;
            }
            left -= static_cast<int>(used);
        }

        _screen.render(_mem, _vic, _cia2.portA());

        /*
         * The work phase in wall time, preempted pauses included:
         * with a 2 ms tick the old rule (only frames without a slice
         * gap) skipped every frame and the average stayed 0. The
         * overrun flag keeps its meaning - the work itself did not
         * fit into the frame budget.
         */
        const unsigned work = PIT::me()->counter() - start;
        _winWorkSum += work;
        if (work > _winWorkMax) {
            _winWorkMax = work;
        }
        if (work > FRAME) {
            ++_winOverruns;
        }
        if (_switches != sw) {
            ++_winPreempted;
        }
        ++_winFrames;

        /* Wait until the frame has taken its 19656 microseconds. The
         * wait yields instead of spinning, so shell and input thread
         * keep getting their turns while the machine is idle. */
        while (PIT::me()->counter() - start < FRAME) {
            Calls::calling(Calls::ID::YIELD);
        }

        /*
         * How long the wait ran beyond the frame time: how late the
         * thread noticed the deadline shows the scheduling pressure.
         */
        const unsigned late = PIT::me()->counter() - (start + FRAME);
        _winLateSum += late;
        if (late > _winLateMax) {
            _winLateMax = late;
        }

        /* Publish the counters once per second of wall time. */
        const unsigned now = PIT::me()->counter();
        if (now - _winStart >= 1000000) {
            _stats.fps = _winFrames;
            _stats.irq = _winIrq;
            _stats.workAvg = (_winFrames > 0) ? _winWorkSum / _winFrames : 0;
            _stats.workMax = _winWorkMax;
            _stats.lateAvg = (_winFrames > 0) ? _winLateSum / _winFrames : 0;
            _stats.lateMax = _winLateMax;
            _stats.overruns = _winOverruns;
            _stats.preempted = _winPreempted;
            _stats.switches = static_cast<unsigned>(
                Scheduler::switchCount - _winSwitches);
            _stats.calls = static_cast<unsigned>(Calls::callCount - _winCalls);
            _stats.valid = true;
            _winStart = now;
            _winSwitches = Scheduler::switchCount;
            _winCalls = Calls::callCount;
            _winFrames = 0;
            _winIrq = 0;
            _winWorkSum = 0;
            _winWorkMax = 0;
            _winLateSum = 0;
            _winLateMax = 0;
            _winOverruns = 0;
            _winPreempted = 0;
        }
    }
}

void C64::screenDump()
{
    /* The screen lives where $D018 points, relative to the VIC bank. */
    const uint8_t bank = static_cast<uint8_t>(~_cia2.portA() & 0x03);
    const uint8_t video = _vic.reg(0x18);
    const uint16_t screenBase = static_cast<uint16_t>(
        (bank << 14) | (((video >> 4) & 0x0f) << 10));

    for (int row = 0; row < Screen::ROWS; ++row) {
        char line[Screen::COLS + 1];
        int len = Screen::COLS;
        for (int col = 0; col < Screen::COLS; ++col) {
            const uint8_t ch = _mem.vicRead(
                static_cast<uint16_t>(screenBase + row * Screen::COLS + col));
            line[col] = screenChar(ch);
        }
        /* Trailing spaces only cost serial bandwidth. */
        while (len > 0 && line[len - 1] == ' ') {
            --len;
        }
        line[len] = '\0';

        /*
         * The dump takes about a tenth of a second of shell time;
         * yielding between the lines keeps the frame pace of the
         * machine and with it the statistics clean.
         */
        VESA::me().print(line);
        VESA::me().print("\n");
        Calls::calling(Calls::ID::YIELD);
    }
}

void C64::screenDumpHex()
{
    /*
     * The same cells as screenDump, but with the raw screen codes and
     * the color RAM in hex: the text form hides which graphics cell a
     * code is, and a comparison with another machine needs the exact
     * values.
     */
    const uint8_t bank = static_cast<uint8_t>(~_cia2.portA() & 0x03);
    const uint8_t video = _vic.reg(0x18);
    const uint16_t screenBase = static_cast<uint16_t>(
        (bank << 14) | (((video >> 4) & 0x0f) << 10));

    VESA::me().print("screen:\n");
    for (int row = 0; row < Screen::ROWS; ++row) {
        for (int col = 0; col < Screen::COLS; ++col) {
            printHexByte(_mem.vicRead(static_cast<uint16_t>(
                screenBase + row * Screen::COLS + col)));
            VESA::me().print(col == Screen::COLS - 1 ? "\n" : " ");
        }
        Calls::calling(Calls::ID::YIELD);
    }
    VESA::me().print("colors:\n");
    for (int row = 0; row < Screen::ROWS; ++row) {
        for (int col = 0; col < Screen::COLS; ++col) {
            printHexByte(static_cast<uint8_t>(_mem.color(
                static_cast<uint16_t>(row * Screen::COLS + col)) & 0x0f));
            VESA::me().print(col == Screen::COLS - 1 ? "\n" : " ");
        }
        Calls::calling(Calls::ID::YIELD);
    }
}

unsigned C64::load(const uint8_t* prg, uint32_t size)
{
    if (prg == nullptr || size < 3) {
        return 0; /* two address bytes and at least one data byte */
    }
    const unsigned addr = static_cast<unsigned>(prg[0])
        | (static_cast<unsigned>(prg[1]) << 8);
    const uint32_t len = size - 2;
    if (addr + len > 0x10000) {
        return 0; /* the file does not fit into the 64 KiB */
    }
    for (uint32_t i = 0; i < len; ++i) {
        _mem.write(static_cast<uint16_t>(addr + i), prg[2 + i]);
    }
    if (addr == 0x0801) {
        /*
         * The end of a BASIC program: LOAD"...",8 moves the variable
         * pointer there on the real machine, without it RUN does not
         * see the new program.
         */
        const unsigned end = addr + len;
        _mem.write(0x2d, static_cast<uint8_t>(end & 0xff));
        _mem.write(0x2e, static_cast<uint8_t>(end >> 8));
    }
    return addr;
}

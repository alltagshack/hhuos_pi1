#include <cstdint> // the uintX_t stuff is cool

#include "apps/Shell.hpp"
#include "threads/Thread.hpp"
#include "threads/Scheduler.hpp"

#include "OS.hpp"
#include "heap/MM.hpp"
#include "devices/Serial.hpp"
#include "devices/VESA.hpp"
#include "devices/CPU.hpp"

#include "exceptions/Dispatcher.hpp"
#include "exceptions/Calls.hpp" // breakpoint() and "syscalls"
#include "kernel/Critical.hpp"
#include "kernel/Ramdisk.hpp"
#include "libs/CharTool.hpp"

#include "c64/C64.hpp"
#include "c64/Dis6502.hpp"

#include "devices/PIT.hpp"
#include "devices/Power.hpp"
#include "devices/Revision.hpp"
#include "devices/Joystick.hpp"
#include "devices/UsbKeyboard.hpp"


static const char* usbSpeedName(uint8_t speed)
{
    switch (speed) {
    case 0: return "high";
    case 1: return "full";
    case 2: return "low";
    default: return "?";
    }
}

static const char* usbKindName(uint8_t kind)
{
    switch (kind) {
    case UsbKeyboard::EMPTY: return "empty";
    case UsbKeyboard::HUB: return "hub";
    case UsbKeyboard::KEYBOARD: return "keyboard";
    case UsbKeyboard::OTHER: return "other";
    case UsbKeyboard::UNKNOWN: return "unreadable";
    default: return "?";
    }
}

void Shell::clean (int end) {
    /*
     * The executed line ends at the position main() cut it. A handler
     * may cut _line a second time while parsing (c64 dump separates
     * its two arguments with a NUL), so scanning for the first '\0'
     * here would take the handler's cut for the line end: the tail of
     * the command ("10000") would become the next line and everything
     * typed afterwards would land behind that NUL, invisible to
     * main(). Callers without a position (addChar, buffer overflow)
     * scan as before - their buffer holds no handler cuts.
     * Everything the input thread appended behind the line - finished
     * or partial - stays in the buffer and becomes the next line.
     * The move has to be atomic against addChar(): interrupts off
     * keeps the input thread from being scheduled in between.
     */
    CriticalSection critical;

    if (end < 0) {
        end = 0;
        while (end < _count && _line[end] != '\0') {
            ++end;
        }
    }
    if (end >= _count) {
        /* No executed line in the buffer: the line was too long. */
        _line[0] = '\0';
        _count = 0;
        return;
    }

    /* Everything behind the '\0', including its terminator. */
    const int rest = _count - end - 1;
    for (int i = 0; i <= rest; ++i) {
        _line[i] = _line[end + 1 + i];
    }
    _count = rest;
}

Shell::Shell () : Thread() {
    _c64 = nullptr;
    _c64Kbd = false;
    _tilde = false;
    /*
     * clean() cuts the buffer at the first '\0' and starts from the
     * count. The object lives on the heap, and the first bytes of the
     * heap are raw RAM on the Pi - QEMU zeroes it, the firmware does
     * not (src/link.ld moved the heap to 0x180000 with the ramdisk).
     * An undefined count made clean() run past the buffer and smash
     * the chunk list, and the boot stopped right after
     * "boot: interrupts enabled".
     */
    _count = 0;
    _line[0] = '\0';
    clean();
}

void Shell::main () {
    for (;;) {
        /*
         * Execute the first complete line. The input thread can append
         * further lines while one is executed, so the cut is at the
         * first newline and clean() keeps what is behind it.
         */
        int end = -1;
        for (int i = 0; i < _count; ++i) {
            if (_line[i] == '\n') {
                end = i;
                break;
            }
        }
        if (end >= 0) {
            _line[end] = '\0';
            tryExecute();
            clean(end);
        } else {
            /*
             * Idle: give the CPU back. Without this yield the loop
             * would spin and take a full scheduler slice in every
             * round robin turn, which cuts the emulated C64 down to
             * a third of its frame rate (see PLAN-timing.md).
             */
            Calls::calling(Calls::ID::YIELD);
        }
    }
}

void Shell::del () {
    {
        /* Atomic against clean() and addChar(). */
        CriticalSection critical;
        if (_count > 0) {
            _count--;
            _line[_count] = '\0';
        }
    }
    VESA::me().del();
}

void Shell::addChar (char c) {
    /* Atomic against clean(), which moves the queued lines. */
    CriticalSection critical;
    _line[_count]   = c;
    _line[_count+1] = '\0';
    /* order the line writes before the count update */
    asm volatile ("" ::: "memory");
    _count++;
    if (_count >= Shell_MAXLINE-1) clean();
}

/* Two of these in a row give the keyboard back to the shell. */
static const char TOSHELL = '~';

bool Shell::toC64 (char c) {
    if (_c64 == nullptr || !_c64Kbd) {
        _tilde = false;
        return false;
    }
    if (c == TOSHELL) {
        /*
         * Tilde is not on the C64 keyboard, so it is free for the
         * way back: the first one only waits for the second.
         */
        VESA::me().print(c);
        if (_tilde) {
            _tilde = false;
            _c64Kbd = false;
            if (VESA::me().separated()) {
                /*
                 * Back to the shell screen, exactly as it was left;
                 * the C64 keeps rendering into its own hidden region.
                 */
                VESA::me().show(VESA::SHELL_REGION);
                VESA::me().display(true);
            }
            VESA::me().print("\nkbd: shell ('c64' back to the c64)\n");
        } else {
            _tilde = true;
        }
        return true;
    }
    _tilde = false;

    /*
     * The sticky modifiers: the serial line has no key up, so a
     * control byte toggles the key held down in the matrix. Ctrl+Space
     * (and Ctrl+@) send 0x00, Ctrl+L 0x0C, Ctrl+6 0x1E in every
     * terminal - with CTRL held the color keys of the machine work.
     */
    if (c == 0x00) {
        VESA::me().print(_c64->toggleCtrl() ? "ctrl: on\n" : "ctrl: off\n");
        return true;
    }
    if (c == 0x0C) {
        const bool on = _c64->toggleCbm();
        /* The second sticky of the character set switch (SHIFT+C=). */
        if (on && _c64->shiftHeld()) {
            VESA::me().print("shift+c=: charset\n");
        } else {
            VESA::me().print(on ? "c=: on\n" : "c=: off\n");
        }
        return true;
    }
    if (c == 0x1E) {
        _c64->restore();
        VESA::me().print("restore\n");
        return true;
    }
    if (c == 0x0F) {
        const bool on = _c64->toggleShift();
        /* The other sticky of the character set switch (SHIFT+C=). */
        if (on && _c64->cbmHeld()) {
            VESA::me().print("shift+c=: charset\n");
        } else {
            VESA::me().print(on ? "shift: on\n" : "shift: off\n");
        }
        return true;
    }

    if (_c64->type(c)) {
        /* the echo comes with the screen mirror */
        VESA::me().print(c);
    }
    return true;
}

bool Shell::toC64Seq (const char* seq, uint8_t len) {
    if (_c64 == nullptr || !_c64Kbd) {
        return false;
    }
    KeyPos pos;
    if (Keymap::findSequence(seq, len, pos)) {
        _c64->press(pos);
        /* no echo: the screen of the machine shows the key */
    }
    /* Consumed either way: unmapped sequences stay off the console. */
    return true;
}

/*
 * Parse a hex address like "fd50" for the "c64 dis" command;
 * CharTool::strToInt only handles decimal.
 */
static uint16_t hexTo16 (const char * str) {
    uint16_t value = 0;
    for (int i = 0; str[i] != '\0'; ++i) {
        const char c = str[i];
        uint8_t digit;
        if (c >= '0' && c <= '9')      digit = c - '0';
        else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
        else break;
        value = static_cast<uint16_t>((value << 4) | digit);
    }
    return value;
}

bool Shell::tryExecute () {
    bool result = true;
    /* The line is already cut at its first newline by main(). */

    if (CharTool::equal(_line, "help")) {
        VESA::me().clear();
        VESA::me().setpos(0, 0, 0);
        
        VESA::me().print(
            "c64             start the emulated C64 (display and keyboard)\n"
            "c64 off         stop it and give display and keyboard back\n"
            "c64 regs        registers of the emulated 6510\n"
            "c64 vic         VIC and bank registers of the machine\n"
            "c64 joy <p> <v> force control port p to v ($00 none, $10 fire)\n"
            "c64 dis fd50    disassemble 16 instructions at a hex address\n"
            "c64 peek 1e2d   one byte of the machine in hex\n"
            "c64 fps         frame rate, work time and IRQ rate of the machine\n"
            "c64 screen      text screen of the machine on the console\n"
            "c64 screen hex  the same with raw codes and colors in hex\n"
            "~~              while the c64 has the keyboard: back to shell\n"
            "ctrl+space      hold CTRL in the machine (the color keys),\n"
            "                ctrl+L = C= key, ctrl+O = SHIFT (graphics),\n"
            "                ctrl+6 = RESTORE, arrows and F1-F8 too\n"
            "mem             info about the heap\n"
            "ramdisk         list the PRG files of the ramdisk\n"
            "ramdisk 524288  use the image at another address\n"
            "load file.prg   copy a PRG into the memory of the machine\n\n"
        );
        VESA::me().print(
            "cls,clr         clear screen (+ set cursor on top left)\n\n"
        );
        VESA::me().print(
            "ps              show process information\n"
            "kill x          kill Thread id x\n"
            "break           test bluescreen and breakpoint\n"
            "fault           test bluescreen and memory access fault\n\n"
        );
        VESA::me().print(
            "halt,reset,off  change system state\n"
            "rev             print board revision number\n"
            "usb             USB host, hub ports and keyboard state\n"
            "ticks           measure tick, call and switch rates (1 second)\n"
            "joy             raw states of the two joystick GPIO ports\n"
            "joy swap        exchange joystick 1 and 2 (short pin header)\n\n"
        );
    } else if (CharTool::equal(_line, "c64")) {
        if (_c64 == nullptr) {
            _c64 = new C64();
            Scheduler::add(_c64);
        }
        /* The keystrokes go to the machine (again). */
        _c64Kbd = true;
        /*
         * The message is printed while the shell screen is still
         * visible, it waits there for the way back with "~~".
         */
        VESA::me().print(
            "kbd: c64 ('~~' back to the shell)\n"
            "sticky: ctrl+space = CTRL (colors 1-8), ctrl+L = C=,\n"
            "        ctrl+O = SHIFT (graphics characters),\n"
            "        ctrl+6 = RESTORE, arrows and F1-F8 are forwarded\n");
        /*
         * The C64 picture has its own region of the virtual screen:
         * the display switches there like the bluescreen does and the
         * console goes silent so no text lands on the picture.
         */
        VESA::me().display(false);
        VESA::me().show(VESA::C64_REGION);

    } else if (CharTool::equal(_line, "c64 off")) {
        if (_c64 != nullptr) {
            _c64Kbd = false;
            const unsigned long id = _c64->_id;
            _c64->stop();
            _c64 = nullptr;
            /*
             * stop() only sets _run: the thread returns from main() at
             * the next frame boundary, kills itself and the scheduler
             * deletes it when it has rotated to the head of the chain.
             * Wait for that here, so a following "c64" never finds two
             * C64 threads in the chain. The YIELD gives the old thread
             * its turns while we wait.
             */
            while (Scheduler::exists(id)) {
                Calls::calling(Calls::ID::YIELD);
            }
            if (VESA::me().separated()) {
                /*
                 * The shell screen was never touched while the C64
                 * had its own region: keep it, only the view and the
                 * console come back.
                 */
                VESA::me().show(VESA::SHELL_REGION);
                VESA::me().display(true);
            } else {
                /* The C64 shared the shell screen: start over. */
                VESA::me().display(true);
                VESA::me().clear();
                VESA::me().setpos(0, 0, 0);
            }
        }

    } else if (CharTool::equal(_line, "c64 regs")) {
        if (_c64 == nullptr) {
            VESA::me().print("no c64 running\n");
        } else {
            Cpu6510& cpu = _c64->cpu();
            Memory& ram = _c64->memory();
            VESA::me().print("C64 6510: pc=");
            VESA::me().print(cpu.pc(), 16, true);
            VESA::me().print(" sp=");
            VESA::me().print(cpu.sp(), 16, true);
            VESA::me().print(" p=");
            VESA::me().print(cpu.p(), 16, true);
            VESA::me().print(" a=");
            VESA::me().print(cpu.a(), 16, true);
            VESA::me().print(" x=");
            VESA::me().print(cpu.x(), 16, true);
            VESA::me().print(" y=");
            VESA::me().print(cpu.y(), 16, true);
            VESA::me().print("\nC64 stack: 01fc=");
            VESA::me().print(static_cast<int>(
                ram.ram(0x01fc) | (ram.ram(0x01fd) << 8)), 16, true);
            VESA::me().print(" 01fe=");
            VESA::me().print(static_cast<int>(
                ram.ram(0x01fe) | (ram.ram(0x01ff) << 8)), 16, true);
            VESA::me().print(" vectors: 0314=");
            VESA::me().print(static_cast<int>(
                ram.ram(0x0314) | (ram.ram(0x0315) << 8)), 16, true);
            VESA::me().print(" 0316=");
            VESA::me().print(static_cast<int>(
                ram.ram(0x0316) | (ram.ram(0x0317) << 8)), 16, true);
            VESA::me().print("\n");
        }

    } else if (CharTool::equal(_line, "c64 vic")) {
        if (_c64 == nullptr) {
            VESA::me().print("no c64 running\n");
        } else {
            Memory& ram = _c64->memory();
            VESA::me().print("c64 vic: d011=");
            VESA::me().print(ram.ioRead(0xd011), 16, true);
            VESA::me().print(" d012=");
            VESA::me().print(ram.ioRead(0xd012), 16, true);
            VESA::me().print(" d016=");
            VESA::me().print(ram.ioRead(0xd016), 16, true);
            VESA::me().print(" d018=");
            VESA::me().print(ram.ioRead(0xd018), 16, true);
            VESA::me().print(" d019=");
            VESA::me().print(ram.ioRead(0xd019), 16, true);
            VESA::me().print(" d01a=");
            VESA::me().print(ram.ioRead(0xd01a), 16, true);
            VESA::me().print(" d021=");
            VESA::me().print(ram.ioRead(0xd021), 16, true);
            VESA::me().print(" d022=");
            VESA::me().print(ram.ioRead(0xd022), 16, true);
            VESA::me().print(" d023=");
            VESA::me().print(ram.ioRead(0xd023), 16, true);
            VESA::me().print(" bank=");
            VESA::me().print(static_cast<int>(~_c64->cia2PortA() & 0x03));
            VESA::me().print(" splits=");
            Vic& vic = _c64->vic();
            VESA::me().print(static_cast<int>(vic.splitCount()));
            for (unsigned i = 0; i < vic.splitCount(); ++i) {
                const Vic::Split& s = vic.splits()[i];
                VESA::me().print(" [");
                VESA::me().print(static_cast<int>(s.line));
                VESA::me().print(":");
                if (s.reg < 0x10) {
                    VESA::me().print("0");
                }
                VESA::me().print(s.reg, 16, true);
                VESA::me().print("=");
                if (s.value < 0x10) {
                    VESA::me().print("0");
                }
                VESA::me().print(s.value, 16, true);
                VESA::me().print("]");
            }
            VESA::me().print(" bg=");
            const uint8_t* dbg = _c64->screen().debugBg();
            for (int i = 0; i < 4; ++i) {
                if (i > 0) {
                    VESA::me().print(",");
                }
                if (dbg[i] < 0x10) {
                    VESA::me().print("0");
                }
                VESA::me().print(dbg[i], 16, true);
            }
            VESA::me().print("\n");
        }

    } else if (CharTool::startsWith(_line, "c64 dis ")) {
        if (_c64 == nullptr) {
            VESA::me().print("no c64 running\n");
        } else {
            uint16_t addr = hexTo16(&(_line[8]));
            char buf[Dis6502::LINE_MAX];
            for (int i = 0; i < 16; ++i) {
                addr = static_cast<uint16_t>(addr
                    + Dis6502::line(addr, C64::disRead, _c64, buf));
                VESA::me().print(buf);
                VESA::me().print("\n");
            }
        }

    } else if (CharTool::startsWith(_line, "c64 peek ")) {
        if (_c64 == nullptr) {
            VESA::me().print("no c64 running\n");
        } else {
            const uint16_t addr = hexTo16(&(_line[9]));
            Memory& ram = _c64->memory();
            /* The I/O area answers through the chips, the rest is RAM. */
            const uint8_t v = (addr >= 0xd000 && addr < 0xe000)
                ? ram.ioRead(addr) : ram.ram(addr);
            VESA::me().print("c64 peek ");
            VESA::me().print(addr, 16, true);
            VESA::me().print(" = ");
            if (v < 0x10) {
                VESA::me().print("0");
            }
            VESA::me().print(v, 16, true);
            VESA::me().print("\n");
        }

    } else if (CharTool::startsWith(_line, "c64 poke ")) {
        /*
         * Write through Memory::write, the very path the 6510 uses,
         * so the PLA decides where the byte lands.  For a register
         * that a game sets in a loop this shows whether the write
         * reaches the chip at all.
         */
        if (_c64 == nullptr) {
            VESA::me().print("no c64 running\n");
        } else {
            char* args = &(_line[9]);
            char* sep = args;
            while (*sep != '\0' && *sep != ' ') {
                ++sep;
            }
            if (*sep == ' ') {
                *sep = '\0';
                const uint16_t addr = hexTo16(args);
                const uint8_t value =
                    static_cast<uint8_t>(hexTo16(sep + 1) & 0xff);
                Memory& ram = _c64->memory();
                ram.write(addr, value);
                const uint8_t back = (addr >= 0xd000 && addr < 0xe000)
                    ? ram.ioRead(addr) : ram.ram(addr);
                VESA::me().print("c64 poke ");
                VESA::me().print(addr, 16, true);
                VESA::me().print(" = ");
                VESA::me().print(value, 16, true);
                VESA::me().print(", reads ");
                VESA::me().print(back, 16, true);
                VESA::me().print("\n");
            } else {
                VESA::me().print("usage: c64 poke <addr> <hexval>\n");
            }
        }

    } else if (CharTool::startsWith(_line, "c64 joy ")) {
        /*
         * Force a control port value, the way newer VICE does it with
         * its "joy" monitor command: the GPIO header has no joystick,
         * so a game that waits for fire would wait forever.  The value
         * is active high like the GPIO read: $00 is "nothing pressed",
         * $10 is fire on port 1 or 2.
         */
        if (_c64 == nullptr) {
            VESA::me().print("no c64 running\n");
        } else {
            char* args = &(_line[8]);
            char* sep = args;
            while (*sep != '\0' && *sep != ' ') {
                ++sep;
            }
            if (*sep == ' ') {
                *sep = '\0';
                const int port = static_cast<int>(hexTo16(args));
                const int value = static_cast<int>(hexTo16(sep + 1) & 0xff);
                _c64->joystick(port, value);
                VESA::me().print("c64 joy ");
                VESA::me().print(port);
                VESA::me().print(" = ");
                VESA::me().print(value, 16, true);
                VESA::me().print("\n");
            } else {
                VESA::me().print("usage: c64 joy <port> <hexval>\n");
            }
        }

    } else if (CharTool::equal(_line, "c64 fps")) {
        if (_c64 == nullptr) {
            VESA::me().print("no c64 running\n");
        } else {
            const C64::Stats s = _c64->stats();
            if (!s.valid) {
                VESA::me().print("c64 not running for one second yet\n");
            } else {
                VESA::me().print("fps ").print(s.fps)
                    .print(" irq ").print(s.irq).print("/s\n")
                    .print("work avg ").print(s.workAvg)
                    .print("us max ").print(s.workMax)
                    .print("us overruns ").print(s.overruns)
                    .print(" preempted ").print(s.preempted).print("\n")
                    .print("late avg ").print(s.lateAvg)
                    .print("us max ").print(s.lateMax).print("us\n")
                    .print("switches ").print(s.switches)
                    .print(" calls ").print(s.calls).print("\n");
            }
        }

    } else if (CharTool::equal(_line, "c64 screen")) {
        if (_c64 == nullptr) {
            VESA::me().print("no c64 running\n");
        } else {
            _c64->screenDump();
        }

    } else if (CharTool::equal(_line, "c64 screen hex")) {
        if (_c64 == nullptr) {
            VESA::me().print("no c64 running\n");
        } else {
            _c64->screenDumpHex();
        }

    } else if (CharTool::startsWith(_line, "c64 dump ")) {
        if (_c64 == nullptr) {
            VESA::me().print("no c64 running\n");
        } else {
            /*
             * Raw RAM as one hex dump, for a comparison against another
             * machine: 'peek' costs a serial round trip per byte, far
             * too slow for a whole address space.  The bytes are read
             * through ram.ram(), independent of the PLA, so the dump
             * is the same on machines with different port settings.
             */
            char* args = &(_line[9]);
            char* sep = args;
            while (*sep != '\0' && *sep != ' ') {
                ++sep;
            }
            if (*sep == ' ') {
                *sep = '\0';
                const uint16_t start = hexTo16(args);
                /*
                 * The length is accumulated wider than 16 bits so that
                 * 'c64 dump 0000 10000' can request the whole address
                 * space - a 16-bit 0xffff would stop one byte short.
                 */
                unsigned len = 0;
                for (const char* p = sep + 1; *p != '\0'; ++p) {
                    const char c = *p;
                    unsigned d;
                    if (c >= '0' && c <= '9') {
                        d = static_cast<unsigned>(c - '0');
                    } else if (c >= 'a' && c <= 'f') {
                        d = static_cast<unsigned>(c - 'a' + 10);
                    } else if (c >= 'A' && c <= 'F') {
                        d = static_cast<unsigned>(c - 'A' + 10);
                    } else {
                        break;
                    }
                    len = (len << 4) | d;
                }
                Memory& ram = _c64->memory();
                for (unsigned i = 0; i < len; ++i) {
                    const uint16_t a = static_cast<uint16_t>(start + i);
                    if ((i & 0x0f) == 0) {
                        VESA::me().print("dump ");
                        VESA::me().print(a, 16, true);
                        VESA::me().print(":");
                    }
                    const uint8_t v = ram.ram(a);
                    VESA::me().print(" ");
                    if (v < 0x10) {
                        VESA::me().print("0");
                    }
                    VESA::me().print(v, 16, true);
                    if ((i & 0x0f) == 0x0f) {
                        VESA::me().print("\n");
                    }
                    /*
                     * A YIELD per line is 4096 round trips for a full
                     * dump and misses the harness timeout; every fourth
                     * line keeps the shell responsive enough.
                     */
                    if ((i & 0x3f) == 0x3f) {
                        Calls::calling(Calls::ID::YIELD);
                    }
                }
                if ((len & 0x0f) != 0) {
                    VESA::me().print("\n");
                }
                VESA::me().print("dump done\n");
            } else {
                VESA::me().print("usage: c64 dump <addr> <len>\n");
            }
        }

    } else if (CharTool::equal(_line, "ramdisk")) {
        /*
         * The list of the image: name, load address and size of
         * every file, the source of the image in the header line.
         */
        uint32_t total = 0;
        if (Ramdisk::image(&total) == nullptr) {
            VESA::me().print("ramdisk: no image at ");
            VESA::me().print(OS::ramdiskAddr, 16);
            VESA::me().print(" (bad magic)\n");
        } else {
            VESA::me().print("ramdisk at ");
            VESA::me().print(OS::ramdiskAddr, 16);
            VESA::me().print(": ");
            VESA::me().print(Ramdisk::count());
            VESA::me().print(" files\n");
            for (unsigned i = 0;; ++i) {
                const char* name;
                unsigned loadAddr;
                uint32_t size;
                if (!Ramdisk::entry(i, &name, &loadAddr, &size)) {
                    break;
                }
                unsigned n = 0;
                VESA::me().print("  ");
                VESA::me().print(name);
                while (name[n] != '\0') {
                    ++n;
                }
                for (; n < 22; ++n) {
                    VESA::me().print(' ');
                }
                VESA::me().print('$');
                /* four hex digits, the print has no field width */
                if (loadAddr < 0x1000) {
                    VESA::me().print('0');
                }
                if (loadAddr < 0x100) {
                    VESA::me().print('0');
                }
                if (loadAddr < 0x10) {
                    VESA::me().print('0');
                }
                VESA::me().print(loadAddr, 16, true);
                VESA::me().print("  ");
                VESA::me().print(size, 10);
                VESA::me().print(" bytes\n");
            }
        }

    } else if (CharTool::startsWith(_line, "ramdisk ")) {
        const uint64_t addr = CharTool::strToInt(&(_line[8]));
        if (addr >= 0x1C000000) {
            VESA::me().print("ramdisk: ");
            VESA::me().print(addr, 16);
            VESA::me().print(" is outside the RAM\n");
        } else {
            OS::ramdiskAddr = addr;
            uint32_t size = 0;
            if (Ramdisk::image(&size) == nullptr) {
                VESA::me().print("ramdisk: no image at ");
                VESA::me().print(addr, 16);
                VESA::me().print(" (bad magic)\n");
            } else {
                VESA::me().print("ramdisk: image at ");
                VESA::me().print(addr, 16);
                VESA::me().print("\n");
            }
        }

    } else if (CharTool::equal(_line, "load")) {
        VESA::me().print("usage: load <file.prg> ('ramdisk' lists them)\n");

    } else if (CharTool::startsWith(_line, "load ")) {
        if (_c64 == nullptr) {
            VESA::me().print("load: start the machine with 'c64' first\n");
        } else {
            const char* name = _line + 5;
            uint32_t size = 0;
            const uint8_t* prg = Ramdisk::file(name, &size);
            if (prg == nullptr) {
                VESA::me().print("load: no such file: ");
                VESA::me().print(name);
                VESA::me().print(" ('ramdisk' lists them)\n");
            } else {
                const unsigned addr = _c64->load(prg, size);
                if (addr == 0) {
                    VESA::me().print("load: image does not fit\n");
                } else {
                    VESA::me().print("load: ");
                    VESA::me().print(name);
                    VESA::me().print(" -> $");
                    if (addr < 0x1000) {
                        VESA::me().print('0');
                    }
                    if (addr < 0x100) {
                        VESA::me().print('0');
                    }
                    if (addr < 0x10) {
                        VESA::me().print('0');
                    }
                    VESA::me().print(addr, 16, true);
                    VESA::me().print(", ");
                    VESA::me().print(size - 2, 10);
                    VESA::me().print(" bytes (RUN in the machine)\n");
                }
            }
        }

    } else if (CharTool::equal(_line, "mem")) {
        OS::mm->dump();
        
    } else if (CharTool::equal(_line, "clr")) {
        VESA::me().clear();
        VESA::me().setpos(0, 0, 0);
    } else if (CharTool::equal(_line, "cls")) {
        VESA::me().clear();
    
    } else if (CharTool::equal(_line, "ps")) {
        Calls::calling(Calls::ID::PS_DUMP);
        
    } else if (CharTool::startsWith(_line, "kill ")) {
        Scheduler::kill(
            static_cast<unsigned long>(CharTool::strToInt(&(_line[5]))));

    } else if (CharTool::equal(_line, "break")) {
        // test register save (the values must fit an ARM mov immediate)
        asm (
            "mov r0,#0x11;"
            "mov r1,#0x22;"
            "mov r2,#0x33;"
            "mov r3,#0x44;"
        );
        breakpoint(42); // Calls.hpp
        
    } else if (CharTool::equal(_line, "fault")) {
        /*
         * Generate a data abort.
         *
         * On the Pi1 there is no MMU, so a read from an unmapped address
         * would go out on the bus (and can hang it). Instead the alignment
         * check is enabled and an unaligned address is read: this always
         * raises a data abort, with or without an MMU.
         */
        unsigned int sctlr;
        __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
        sctlr |= 0x2; // SCTLR.A: alignment fault on unaligned accesses
        __asm__ volatile("mcr p15, 0, %0, c1, c0, 0" ::"r"(sctlr));
        __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
        __asm__ volatile("nop\n\tnop\n\tnop");

        volatile unsigned int r =
            *reinterpret_cast<volatile unsigned int*>(0x80000002);
        r++;

        // only reachable if the alignment check did not fire
        VESA::me().print("fault: no abort happened\n");
        
    } else if (CharTool::equal(_line, "halt")) {
        CPU::me().halt();
        
    } else if (CharTool::equal(_line, "reset")) {
        Power::reset();
        
    } else if (CharTool::equal(_line, "off")) {
        Power::poweroff();
        
    } else if (CharTool::equal(_line, "rev")) {
        
        VESA::me().print("Pi revision code: ")
            .print((long)Revision::get(), 16)
            .print("\n");

    } else if (CharTool::equal(_line, "usb")) {
        UsbKeyboard* usb = UsbKeyboard::me();
        usb->sample();
        const UsbKeyboard::Info& u = usb->info();
        VESA& v = VESA::me();

        v.print("usb: DWC2 host HPRT0=")
            .print(u.hprt0, 16, true)
            .print(" power=").print(u.usbPowerOk ? "on" : "fail")
            .print(" initialized=").print(u.initialized)
            .print(" ready=").print(u.ready).print("\n");
        v.print("pwr: before=").print(u.powerBefore, 16, true)
         .print(u.powerQueryBeforeOk ? " ok" : " fail")
         .print(" set=").print(u.powerSetResult, 16, true)
         .print(u.powerCallOk ? " ok" : " fail")
         .print(" after=").print(u.powerAfter, 16, true)
         .print(u.powerQueryAfterOk ? " ok" : " fail").print("\n");
        v.print("core: GUSBCFG=").print(u.coreGusbcfg, 16, true)
         .print(" GAHBCFG=").print(u.coreGahbcfg, 16, true)
         .print(" HCFG=").print(u.coreHcfg, 16, true)
         .print(" GINTSTS=").print(u.coreGintsts, 16, true).print("\n");
        v.print("setup: GUSBCFG=").print(u.setupGusbcfg, 16, true)
         .print(" GAHBCFG=").print(u.setupGahbcfg, 16, true)
         .print(" HCFG=").print(u.setupHcfg, 16, true).print("\n");
        v.print("       HPRT0=").print(u.setupHprt0, 16, true)
         .print(" GINTSTS=").print(u.setupGintsts, 16, true).print("\n");

        v.print("root: ");
        if (u.rootAddress != 0) {
            v.print("addr=").print(static_cast<int>(u.rootAddress), 10)
             .print(" speed=").print(usbSpeedName(u.rootSpeed))
             .print(" class=").print(static_cast<int>(u.rootClass), 16, true)
             .print(" vid=").print(static_cast<int>(u.rootVendor), 16, true)
             .print(" pid=").print(static_cast<int>(u.rootProduct), 16, true)
             .print(" (")
             .print(usbKindName(u.rootKind))
             .print(")");
        } else {
            v.print("no device, speed=").print(usbSpeedName(u.rootSpeed));
        }
        v.print("\n");

        if (u.hubPorts > 0) {
            v.print("hub ports: ").print(static_cast<int>(u.hubPorts), 10)
             .print("\n");
            for (uint8_t i = 0; i < u.hubPorts; ++i) {
                const UsbKeyboard::PortInfo& p = u.ports[i];
                v.print("  port ").print(static_cast<int>(i + 1), 10)
                 .print(": status=")
                 .print(static_cast<int>(p.status), 16, true)
                 .print(" ").print(usbKindName(p.kind));
                if (p.kind != UsbKeyboard::EMPTY) {
                    v.print(" speed=").print(usbSpeedName(p.speed))
                     .print(" addr=").print(static_cast<int>(p.address), 10)
                     .print(" class=")
                     .print(static_cast<int>(p.deviceClass), 16, true)
                     .print(" vid=")
                     .print(static_cast<int>(p.vendor), 16, true)
                     .print(" pid=")
                     .print(static_cast<int>(p.product), 16, true);
                    if (p.configTotal != 0) {
                        v.print(" cfg=").print(p.configTotal, 10);
                    }
                    if (p.error != nullptr) {
                        v.print(" err=").print(p.error);
                    }
                }
                v.print("\n");
            }
        }

        if (u.keyboardAddress != 0) {
            v.print("keyboard: addr=")
             .print(static_cast<int>(u.keyboardAddress), 10)
             .print(" if=").print(static_cast<int>(u.keyboardInterface), 10)
             .print(" ep=").print(static_cast<int>(u.keyboardEndpoint), 10)
             .print(" mps=").print(static_cast<int>(u.keyboardMps), 10)
             .print(" speed=").print(usbSpeedName(u.keyboardSpeed));
            if (u.keyboardSplit) {
                v.print(" via hub=")
                 .print(static_cast<int>(u.keyboardHubAddress), 10)
                 .print(" port=")
                 .print(static_cast<int>(u.keyboardHubPort), 10)
                 .print(" split");
            }
            v.print("\n");
        }

        v.print("last: HCINT=").print(u.lastHcint, 16, true)
         .print(" HCTSIZ=").print(u.lastHctsiz, 16, true)
         .print(" HCCHAR=").print(u.lastHcchar, 16, true)
         .print("\n     HCSPLT=").print(u.lastHcsplt, 16, true)
         .print(" HCDMA=").print(u.lastHcdma, 16, true).print("\n");
        v.print("hw: SNPSID=").print(u.gsnpsid, 16, true)
         .print(" GHWCFG2=").print(u.ghwcfg2, 16, true)
         .print(" GHWCFG3=").print(u.ghwcfg3, 16, true)
         .print(" GHWCFG4=").print(u.ghwcfg4, 16, true).print("\n");
        v.print("irq: HFIR=").print(u.hfir, 16, true)
         .print(" HFNUM=").print(u.hfnum, 16, true).print("\n");
        v.print("ctl: GUSBCFG=").print(u.gusbcfg, 16, true)
         .print(" GAHBCFG=").print(u.gahbcfg, 16, true)
         .print(" GRSTCTL=").print(u.grstctl, 16, true)
         .print(" GOTGCTL=").print(u.gotgctl, 16, true)
         .print("\n     GINTSTS=").print(u.gintsts, 16, true)
         .print(" HCFG=").print(u.hcfg, 16, true)
         .print(" PCGCTL=").print(u.pcgctl, 16, true)
         .print(" HPRT0=").print(u.hprt0Now, 16, true).print("\n");
        v.print("fifo: GRXFSIZ=").print(u.grxfsiz, 16, true)
         .print(" GNPTXFSIZ=").print(u.gnptxfsiz, 16, true)
         .print(" HPTXFSIZ=").print(u.hptxfsiz, 16, true).print("\n");
        v.print("now: HCCHAR=").print(u.hccharNow, 16, true)
         .print(" HCINT=").print(u.hcintNow, 16, true)
         .print(" HCTSIZ=").print(u.hctsizNow, 16, true)
         .print(" HCSPLT=").print(u.hcspltNow, 16, true)
         .print("\n     HCDMA=").print(u.hcdmaNow, 16, true).print("\n");

        if (u.error != nullptr) {
            v.print("state: error: ").print(u.error).print("\n");
        } else if (u.ready) {
            v.print("state: ready\n");
        } else {
            v.print("state: not ready\n");
        }

    } else if (CharTool::equal(_line, "ticks")) {
        /*
         * Measure the rates over one second of wall time. The counter
         * of the free running 1 MHz system timer is used as clock, so
         * the result does not depend on the scheduler itself.
         */
        unsigned long systimeStart = OS::systime;
        unsigned long callStart = Calls::callCount;
        unsigned long switchStart = Scheduler::switchCount;
        unsigned long trigStart = PIT::me()->triggers();
        unsigned int counterStart = PIT::me()->counter();
        while (PIT::me()->counter() - counterStart < 1000000) {
        }

        const unsigned long tickDelta = OS::systime - systimeStart;
        const unsigned long callDelta = Calls::callCount - callStart;
        const unsigned long switchDelta = Scheduler::switchCount - switchStart;
        const unsigned long trigDelta = PIT::me()->triggers() - trigStart;
        const int cmpDist = static_cast<int>(
            PIT::me()->comparator() - PIT::me()->counter());

        VESA::me().print("ticks/s:     ").print(tickDelta, 10).print("\n");
        VESA::me().print("calls/s:     ").print(callDelta, 10).print("\n");
        VESA::me().print("switches/s:  ").print(switchDelta, 10).print("\n");
        VESA::me().print("triggers/s:  ").print(trigDelta, 10).print("\n");
        VESA::me().print("cmp in us:   ").print(cmpDist, 10).print("\n");
        VESA::me().print("mode:        ").print(Scheduler::_mode, 10).print("\n");
        VESA::me().print("threads:     ").print(Scheduler::chain.size(), 10).print("\n");
    
    } else if (CharTool::equal(_line, "joy swap")) {
        /*
         * For the short header that only reaches the pins of port 1:
         * the stick then answers on the port the games ask for.
         */
        const bool on = Joystick::toggleSwap();
        VESA::me().print("joystick ports: ")
            .print(on ? "swapped" : "normal").print("\n");

    } else if (CharTool::equal(_line, "joy")) {
        /*
         * Raw pin states of the two control ports, for the wiring
         * test before a game runs: 1 = switch open, 0 = pressed.
         */
        VESA::me().print("joy 1: ").print(Joystick::read(1), 16);
        VESA::me().print("  joy 2: ").print(Joystick::read(2), 16);
        VESA::me().print(
            "  (bit 0-4: up down left right fire, 0 = pressed)");
        if (Joystick::swapped()) {
            VESA::me().print(", ports swapped");
        }
        VESA::me().print("\n");
    
    } else {
        result = false;
        /* an unknown but non empty line is shown, so typos are visible */
        if (_line[0] != '\0') {
            VESA::me().print("? ");
            VESA::me().print(_line);
            VESA::me().print("\n");
        }
    }
    
    VESA::me().setColor(VESA::RGB::lightgray, VESA::RGB::black);
    /* clean() runs in main() after this, it keeps queued input. */

    return result;
}

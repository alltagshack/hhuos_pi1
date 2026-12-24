#include "Bluescreen.hpp"

#include "OS.hpp"
#include "devices/Power.hpp"
#include "devices/Serial.hpp"
#include "devices/VESA.hpp"
#include "libs/CharTool.hpp"
#include "threads/Scheduler.hpp"

namespace {

/*
 * The bluescreen has to work autonomously in the error case. If a second
 * fault happens while it is on screen, the abort vector resets the stack
 * and a redraw would recurse forever - so the system halts instead.
 */
bool inBluescreen = false;

/*
 * The bluescreen runs with interrupts disabled and redraws itself in a
 * loop until the user sends a serial command.
 */
bool interacting = true;
int base = 16;
int addrOff = 0;
uint32_t mem = 0;

const char* typeName(unsigned long type)
{
    switch (type) {
    case Bluescreen::FIQ:
        return "FIQ";
    case Bluescreen::IRQ:
        return "IRQ without service routine";
    case Bluescreen::SERROR:
        return "SError (asynchronous)";
    case Bluescreen::DEBUG:
        return "Supervisor CALL without service routine";
    case Bluescreen::PREFETCH_ABORT:
        return "Prefetch Abort (instruction fetch)";
    case Bluescreen::DATA_ABORT:
        return "Data Abort";
    default:
        return "Unknown exception";
    }
}

void hex(unsigned long long value)
{
    char buf[20];
    int pos = CharTool::bit64ToStr(value, buf, 16, true);
    buf[pos] = '\0';
    OS::serial->write(buf);
}

/// Undo the alignment check that the "fault" command switched on.
void restoreAlignmentCheck()
{
    uint32_t sctlr;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    sctlr &= ~0x2u;
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0" ::"r"(sctlr));
}

/// Print one memory cell with the address; matching values get a color.
void dumpCell(uint32_t address, uint32_t sp, uint32_t pc, uint32_t lr,
    uint32_t fault)
{
    if (address >= 0x8000 && address < 0x20000000) {
        if (address == sp) {
            VESA::me().setColor(VESA::RGB::sun, VESA::RGB::brown);
        } else if (address == pc) {
            VESA::me().setColor(VESA::RGB::black, VESA::RGB::lightblue);
        } else if (address == fault) {
            VESA::me().setColor(VESA::RGB::lightred, VESA::RGB::black);
        } else if (address == lr) {
            VESA::me().setColor(VESA::RGB::lightgray, VESA::RGB::gray);
        } else {
            VESA::me().setColor(VESA::RGB::white, VESA::RGB::blue);
        }

        VESA::me().print(address, 16, true);
        VESA::me().print(":");
        VESA::me().print(*reinterpret_cast<volatile uint32_t*>(address),
            base == 0 ? 10 : base, true);
    } else {
        VESA::me().setColor(VESA::RGB::white, VESA::RGB::blue);
        VESA::me().print("--------:--------");
    }
}

void drawScreen(unsigned long type, unsigned long code, unsigned long status)
{
    /* the second half of the double height virtual screen */
    VESA::me().offset(VESA::me()._yres, false);
    VESA::me().setColor(VESA::RGB::white, VESA::RGB::blue);
    VESA::me().clear(VESA::RGB::blue);

    VESA::me().setpos(0, 0, 0);
    VESA::me().print("OS EXCEPTION\n");
    VESA::me().print(typeName(type));
    VESA::me().print("\n\n");

    VESA::me().print("type:           ");
    switch (type) {
    case Bluescreen::IRQ:
        VESA::me().print("IRQ, line=").print(code, 10);
        break;
    case Bluescreen::DEBUG:
        VESA::me().print("CALL #").print(code, 10);
        break;
    case Bluescreen::PREFETCH_ABORT:
    case Bluescreen::DATA_ABORT:
        VESA::me().print("ABORT, status=").print(status, 16, true);
        break;
    default:
        VESA::me().print(typeName(type));
        break;
    }
    VESA::me().print("\n");

    const uint32_t sp = reinterpret_cast<uint32_t>(OS::context);
    const uint32_t pc = OS::context != nullptr ? OS::context[14] : 0;
    const uint32_t lr = OS::context != nullptr ? OS::context[13] : 0;
    const uint32_t spsr = OS::context != nullptr ? OS::context[15] : 0;

    if (type == Bluescreen::PREFETCH_ABORT || type == Bluescreen::DATA_ABORT) {
        VESA::me().setColor(VESA::RGB::lightred, VESA::RGB::black);
        VESA::me().print("fault addr.:    ").print(code, 16, true).print("\n");
        VESA::me().setColor(VESA::RGB::lightgreen, VESA::RGB::black);
        VESA::me().print("instr. addr.:   ").print(pc - 8, 16, true).print("\n");
    } else {
        VESA::me().setColor(VESA::RGB::lightgreen, VESA::RGB::black);
        VESA::me().print("instr. addr.:   ").print(pc, 16, true).print("\n");
    }

    VESA::me().setColor(VESA::RGB::white, VESA::RGB::blue);
    VESA::me().print("SPSR:           ").print(spsr, 16, true).print("\n");

    uint32_t sctlr = 0;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    VESA::me().print("system control: ").print(sctlr, 16, true).print("\n");
    VESA::me().setColor(VESA::RGB::sun, VESA::RGB::brown);
    VESA::me().print("old SP:         ").print(sp, 16, true).print("\n");
    VESA::me().setColor(VESA::RGB::white, VESA::RGB::blue);

    VESA::me().print("\nSAVED PROGRAM STATUS DETAILS\n\n");

    VESA::me().print("Flags:           ");
    if ((spsr >> 31) & 1) VESA::me().print("N ");
    if ((spsr >> 30) & 1) VESA::me().print("Z ");
    if ((spsr >> 29) & 1) VESA::me().print("C ");
    if ((spsr >> 28) & 1) VESA::me().print("oVerflow ");
    VESA::me().print("\nIRQ/FIQ mask:    I=");
    VESA::me().print((spsr >> 7) & 1, 10);
    VESA::me().print(" F=");
    VESA::me().print((spsr >> 6) & 1, 10);
    VESA::me().print("\nThumb:           T=");
    VESA::me().print((spsr >> 5) & 1, 10); // CPSR bit 5 is T
    VESA::me().print("\nMode:            ");
    switch (spsr & 0x1F) {
    case 0x10: VESA::me().print("USR (0x10)"); break;
    case 0x11: VESA::me().print("FIQ (0x11)"); break;
    case 0x12: VESA::me().print("IRQ (0x12)"); break;
    case 0x13: VESA::me().print("SVC (0x13)"); break;
    case 0x17: VESA::me().print("ABT (0x17)"); break;
    case 0x1B: VESA::me().print("UND (0x1B)"); break;
    case 0x1F: VESA::me().print("SYS (0x1F)"); break;
    default: VESA::me().print("unknown"); break;
    }
    VESA::me().print("\n\n");

    /* registers: two columns, Pi1 register set */
    const char* names[16] = { "r0 ", "r1 ", "r2 ", "r3 ", "r4 ", "r5 ",
        "r6 ", "r7 ", "r8 ", "r9 ", "r10", "r11", "r12", "lr ", "pc ", "psr" };
    for (int i = 0; i < 16 && OS::context != nullptr; ++i) {
        const int col = (i < 8) ? 0 : 27;
        const int row = 16 + (i % 8);
        VESA::me().setpos(col, row, 0);
        if (i == 15) {
            VESA::me().setColor(VESA::RGB::black, VESA::RGB::yellow);
        } else if (i == 14) {
            VESA::me().setColor(VESA::RGB::black, VESA::RGB::lightblue);
        } else {
            VESA::me().setColor(VESA::RGB::white, VESA::RGB::blue);
        }
        VESA::me().print(names[i]).print("= ");
        VESA::me().print(OS::context[i], 16, true);
        VESA::me().print(" "); // separates the values on the serial port
    }
    VESA::me().setColor(VESA::RGB::white, VESA::RGB::blue);
    VESA::me().setpos(54, 16, 54);
    VESA::me().print("bluescreen SP:");
    VESA::me().setpos(54, 17, 54);
    VESA::me().print("see old SP");

    VESA::me().setColor(VESA::RGB::white, VESA::RGB::blue);
    VESA::me().setpos(0, 25, 0);
    VESA::me().print("DISPLAY MEMORY:  ");
    VESA::me().print(mem + 0x60 + addrOff, 16, true);
    VESA::me().print(" till ");
    VESA::me().print(mem - 0x60 + addrOff, 16, true);
    VESA::me().print(base == 16 ? " as hex\n" : " as integer\n");

    /*
     * Three columns of memory around the old stack pointer:
     * 3 columns x 16 rows x 4 bytes = 192 bytes.
     */
    for (int row = 0; row < 16; ++row) {
        for (int col = 0; col < 3; ++col) {
            const uint32_t address =
                mem + 0x60 + addrOff - ((col * 16) + row) * 4;
            VESA::me().setpos(col * 27, 27 + row, col * 27);
            dumpCell(address, sp, pc, lr, code);
        }
    }

    VESA::me().setColor(VESA::RGB::black, VESA::RGB::yellow);
    VESA::me().setpos(0, 45, 0);
    VESA::me().print("yellow: old SP   blue: pc   red: fault addr   gray: lr");
    VESA::me().setColor(VESA::RGB::white, VESA::RGB::blue);
}

} // namespace

extern "C" bool bluescreen(unsigned long type, unsigned long code,
    unsigned long status)
{
    /* Interrupts stay off: this is the end of the road. */
    __asm__ volatile("cpsid i" ::: "memory");

    if (inBluescreen) {
        /*
         * Nested fault: no drawing, no recursion. The abort vector has
         * already reset the exception stack, so only a minimal message
         * on the serial port and a halt.
         */
        if (OS::serial != nullptr) {
            OS::serial->write("\nNESTED FAULT - halting the system\n");
        }
        for (;;) {
            __asm__ volatile("wfi" ::: "memory");
        }
    }
    inBluescreen = true;

    const uint32_t sp = reinterpret_cast<uint32_t>(OS::context);
    mem = sp;
    base = 16;
    addrOff = 0;

    /* summary on the serial port (the screen shows the details) */
    OS::serial->write("\nBLUE SCREEN: ");
    OS::serial->write(typeName(type));
    OS::serial->write(" code=");
    hex(code);
    OS::serial->write(" status=");
    hex(status);
    OS::serial->write("\n");

    for (;;) {
        drawScreen(type, code, status);

        OS::serial->write(
            "DEBUG:\n"
            "- MEM addr [-/b/B/1]=back or [+/f/F/2]=forward\n"
            "  (0x80, 0x1_0000, 0x10_0000, 0x100_0000)\n"
            "- display as [h]ex or [i]nteger\n"
            "- display [s]tack\n"
            "- [n]ext instr. (skip the faulting one) or [q]uit\n"
            "- [r]eset, power [o]ff, [p]s or next [t]hread switch\n");

        interacting = true;
        while (interacting) {
            if (OS::serial->readReady()) {
                const unsigned char ch = OS::serial->read();

                if (ch == 'h') {
                    OS::serial->write("hex\n");
                    base = 16;
                    interacting = false;
                } else if (ch == 'i') {
                    OS::serial->write("integer\n");
                    base = 10;
                    interacting = false;
                } else if (ch == '-') {
                    OS::serial->write("display memory -128 Byte\n");
                    addrOff -= 0x80;
                    interacting = false;
                } else if (ch == '+') {
                    OS::serial->write("display memory +128 Byte\n");
                    addrOff += 0x80;
                    interacting = false;
                } else if (ch == 'b') {
                    OS::serial->write("display memory -64k Byte\n");
                    addrOff -= 0x10000;
                    interacting = false;
                } else if (ch == 'f') {
                    OS::serial->write("display memory +64k Byte\n");
                    addrOff += 0x10000;
                    interacting = false;
                } else if (ch == 'B') {
                    OS::serial->write("display memory -1MB\n");
                    addrOff -= 0x100000;
                    interacting = false;
                } else if (ch == 'F') {
                    OS::serial->write("display memory +1MB\n");
                    addrOff += 0x100000;
                    interacting = false;
                } else if (ch == '1') {
                    OS::serial->write("display memory -16MB\n");
                    addrOff -= 0x1000000;
                    interacting = false;
                } else if (ch == '2') {
                    OS::serial->write("display memory +16MB\n");
                    addrOff += 0x1000000;
                    interacting = false;
                } else if (ch == 's') {
                    OS::serial->write("display memory of old SP\n");
                    addrOff = 0;
                    mem = sp;
                    interacting = false;
                } else if (ch == 'n') {
                    OS::serial->write("next instruction\n");
                    if (type == Bluescreen::PREFETCH_ABORT
                        || type == Bluescreen::DATA_ABORT) {
                        /* LR points behind the faulting instruction */
                        OS::context[14] -= 4;
                        restoreAlignmentCheck();
                    }
                    VESA::me().offset(-1 * VESA::me()._yres, false);
                    inBluescreen = false;
                    return true;
                } else if (ch == 'q') {
                    OS::serial->write("quit to syndrom address\n");
                    if (type == Bluescreen::PREFETCH_ABORT
                        || type == Bluescreen::DATA_ABORT) {
                        /*
                         * LR points 8 bytes behind the faulting
                         * instruction, so -4 resumes at the instruction
                         * directly after it (the alignment check that
                         * "fault" switched on is switched off again).
                         */
                        OS::context[14] -= 4;
                        restoreAlignmentCheck();
                    }
                    VESA::me().offset(-1 * VESA::me()._yres, false);
                    inBluescreen = false;
                    return true;
                } else if (ch == 'r') {
                    OS::serial->write("reset\n");
                    Power::reset();
                } else if (ch == 'o') {
                    OS::serial->write("power off\n");
                    Power::poweroff();
                } else if (ch == 'p') {
                    OS::serial->write("process snapshot\n");
                    Scheduler::dump();
                } else if (ch == 't') {
                    OS::serial->write("next and thread switch\n");
                    if (type == Bluescreen::PREFETCH_ABORT
                        || type == Bluescreen::DATA_ABORT) {
                        OS::context[14] -= 4;
                    }
                    Scheduler::switchover();
                    VESA::me().offset(-1 * VESA::me()._yres, false);
                    inBluescreen = false;
                    return true;
                }
            }
        }
    }
}

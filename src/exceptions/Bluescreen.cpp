#include "Bluescreen.hpp"

#include "OS.hpp"
#include "devices/Serial.hpp"
#include "devices/VESA.hpp"
#include "libs/CharTool.hpp"

namespace {

void hex(unsigned long long value)
{
    char buf[20];
    int pos = CharTool::bit64ToStr(value, buf, 16, true);
    buf[pos] = '\0';
    OS::serial->write(buf);
}

} // namespace

/*
 * DEBUG: called from the abort vectors in startup.S. Prints the saved
 * registers of the faulting context to the serial port and then ends in
 * the bluescreen.
 */
extern "C" void abort_debug(uint32_t* regs, unsigned long type)
{
    OS::serial->write("\nABORT type=");
    hex(type);
    for (int i = 0; i <= 13; ++i) {
        OS::serial->write(" r");
        if (i < 13) {
            hex(i);
        } else {
            OS::serial->write("lr");
        }
        OS::serial->write("=");
        hex(regs[i]);
    }
    OS::serial->write("\n");

    bluescreen(type, regs[13]);
}

namespace {

const char* typeName(unsigned long type)
{
    switch (type) {
    case Bluescreen::FIQ:
        return "FIQ";
    case Bluescreen::IRQ:
        return "IRQ without service routine";
    case Bluescreen::SERROR:
        return "SError";
    case Bluescreen::DEBUG:
        return "Call without service routine";
    case Bluescreen::PREFETCH_ABORT:
        return "Prefetch Abort";
    case Bluescreen::DATA_ABORT:
        return "Data Abort";
    default:
        return "Unknown exception";
    }
}

} // namespace

extern "C" void bluescreen(unsigned long type, unsigned long code)
{    /* Interrupts stay off: this is the end of the road. */
    __asm__ volatile("cpsid i" ::: "memory");

    VESA::me().setColor(VESA::RGB::lightred, VESA::RGB::black);
    VESA::me().setpos(0, 0, 0);
    VESA::me().print("\nBLUE SCREEN\n");
    VESA::me().print(typeName(type));
    VESA::me().print("\ncode: ");
    VESA::me().print(code, 16, true);
    VESA::me().print("\n\nsaved context (OS::context):\n");

    for (int i = 0; i < 16 && OS::context != nullptr; ++i) {
        VESA::me().print("r");
        if (i < 13) {
            VESA::me().print(i, 10);
        } else if (i == 13) {
            VESA::me().print("lr");
        } else if (i == 14) {
            VESA::me().print("pc");
        } else {
            VESA::me().print("psr");
        }
        VESA::me().print("=");
        VESA::me().print(OS::context[i], 16, true);
        VESA::me().print((i % 4 == 3) ? "\n" : "  ");
    }

    for (;;) {
        __asm__ volatile("wfi");
    }
}

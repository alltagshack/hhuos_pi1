#include <cstdint> // the uintX_t stuff is cool

#include "OS.hpp"

#include "heap/MMLinkedList.hpp"

#include "exceptions/Dispatcher.hpp"
#include "exceptions/LIC.hpp"
#include "exceptions/Calls.hpp"            // calls and breakpoint
#include "exceptions/SysinfoCall.hpp"
#include "exceptions/PsDumpCall.hpp"

#include "threads/Scheduler.hpp"
#include "devices/CPU.hpp"
#include "devices/PIT.hpp"
#include "devices/UART0.hpp"
#include "devices/VESA.hpp"
#include "devices/ActLed.hpp"

#include "libs/CharTool.hpp"

#include "apps/Shell.hpp"
#include "apps/Interact.hpp"

/* Provided by the linker script. */
extern "C" uint8_t __bss_end[];

extern "C" void kernel_main() {

    // set a serial interface (we use it as keyboard replacement)
    OS::serial = &(UART0::me());
    OS::serial->write("booting ...\n");
    /* Stage 2: the UART is up.  A silent console from here on is a
     * clock/baud problem, not a kernel that never started. */
    actLedPulse(2);

    CPU::me().disable_int();
        // create a free map of (interrupt) service routines
        Dispatcher::init();
        // create a free map of (call) service routines
        Calls::init();
        // init tells the legacy interrupt controller which lines to forward
        LIC::init();
        // set a flag in the Thread Scheduler to still NOT react on timer interrupts
        Scheduler::init();

        // set a memory management with chunks (alloc and free)
        OS::mm = &(MMLinkedList::me());
        OS::serial->write("boot: memory ready\n");

        // assign system timer interrupts to the ServiceRoutine
        PIT::me()->plugin();
        // assign some example system call service routines
        SysinfoCall::me()->plugin();
        PsDumpCall::me()->plugin();

    CPU::me().enable_int();
    OS::serial->write("boot: interrupts enabled\n");

    // create some Threads for the Scheduler
    OS::shell = new Shell();
    Interact * key = new Interact();

    // add the shell to execute some commands
    Scheduler::add(OS::shell);
    // add the interactive Thread, which feeds the shell with key input (serial)
    Scheduler::add(key);
    OS::serial->write("boot: threads ready\n");

    // welcome ------------------------------------------------
    const uint32_t kernelSize =
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(__bss_end)) - 0x8000;

    VESA::me().setColor(VESA::RGB::lightgray, VESA::RGB::black);
    VESA::me().print("C64 Pi1 OS\n")
        .print(kernelSize/1024, 10)
        .print("K KERNEL SIZE\n")
        .print("build " __DATE__ " " __TIME__ "\n")
        .print((OS::mm->unused())/(1024*1014), 10)
        .print("M BYTES FREE\n");

    /* Stage 3: the framebuffer request was answered and the welcome
     * text is on the screen - everything the boot needs works. */
    actLedPulse(3);

    /*
     * Discard everything that arrived while the kernel was booting.
     * A partially received first line would otherwise sit in the shell
     * input and swallow the first real command.
     */
    unsigned int discarded = 0;
    while (UART0::me().readReady()) {
        (void)UART0::me().read();
        ++discarded;
    }
    if (discarded > 0) {
        char buf[12];
        int pos = CharTool::bit64ToStr(discarded, buf, 10, true);
        buf[pos] = '\0';
        OS::serial->write("boot: discarded ");
        OS::serial->write(buf);
        OS::serial->write(" serial bytes\n");
    }

    /*
     * let the scheduler run on a non-empty chain of Threads!
     * it set a flag in the Thread Scheduler to DO react on timer interrupts.
     * endless loop integrated!
     */
    Scheduler::run();
}

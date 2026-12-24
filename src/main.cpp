#include "OS.hpp"
#include "devices/Uart.hpp"
#include "devices/VESA.hpp"
#include "heap/MMLinkedList.hpp"
#include "kernel/Critical.hpp"
#include "kernel/InterruptController.hpp"
#include "kernel/SystemTimer.hpp"
#include "threads/Scheduler.hpp"
#include "threads/Thread.hpp"

namespace {

/*
 * Each demo thread prints its own line on the screen, so the scheduler
 * can be seen working on the display.
 */
class ThreadA : public Thread {
public:
    ThreadA()
        : Thread(false)
    {
    }

    void main() override
    {
        unsigned long counter = 0;

        for (;;) {
            /* One line must be printed atomically, or the cursor is
             * shared with the other thread in between. */
            {
                CriticalSection guard;
                VESA::me().setpos(1, 4, 1);
                VESA::me().print("[A] screen line, run ");
                VESA::me().print(counter++, 10);
                VESA::me().print("   ");
            }

            Uart::puts("[A] ");
            for (volatile uint32_t i = 0; i < 400000; ++i) {
            }
        }
    }

    char* name() override
    {
        return const_cast<char*>("thread-a");
    }
};

class ThreadB : public Thread {
public:
    ThreadB()
        : Thread(false)
    {
    }

    void main() override
    {
        unsigned long counter = 0;

        for (;;) {
            {
                CriticalSection guard;
                VESA::me().setpos(1, 5, 1);
                VESA::me().print("[B] screen line, run ");
                VESA::me().print(counter++, 10);
                VESA::me().print("   ");
            }

            Uart::puts("[B] ");
            for (volatile uint32_t i = 0; i < 400000; ++i) {
            }
        }
    }

    char* name() override
    {
        return const_cast<char*>("thread-b");
    }
};

} // namespace

extern "C" void kernel_main()
{
    Uart::init(115200);
    Uart::puts("\nPi1 hhuOS C64 - M2 boot\n");

    OS::mm = &MMLinkedList::me();

    VESA::me().clear();
    VESA::me().rect(0, 0, 639, 479, Graphics::RGB::white);
    VESA::me().setpos(1, 1, 1);
    VESA::me().setColor(Graphics::RGB::lightgreen, Graphics::RGB::black);
    VESA::me().print("Pi1 hhuOS C64 - M2 boot\n");
    VESA::me().setColor(Graphics::RGB::lightgray, Graphics::RGB::black);
    VESA::me().print("heap free: ");
    VESA::me().print(OS::mm->unused(), 10);
    VESA::me().print(" bytes\n");

    Uart::puts("fb xres=");
    Uart::putDec(VESA::me()._xres);
    Uart::puts(" yres=");
    Uart::putDec(VESA::me()._yres);
    Uart::puts(" bpp=");
    Uart::putDec(VESA::me()._bpp);
    Uart::puts(" lfb=");
    Uart::putHex(reinterpret_cast<uint32_t>(VESA::me()._lfb));
    Uart::puts("\n");

    Scheduler::init();
    Scheduler::add(new ThreadA());
    Scheduler::add(new ThreadB());

    InterruptController::enable(SystemTimer::Irq);
    SystemTimer::init(1000);

    Scheduler::run();
}

#include "OS.hpp"
#include "devices/Uart.hpp"
#include "heap/MMLinkedList.hpp"
#include "kernel/InterruptController.hpp"
#include "kernel/SystemTimer.hpp"
#include "threads/Scheduler.hpp"
#include "threads/Thread.hpp"

namespace {

class ThreadA : public Thread {
public:
    ThreadA()
        : Thread(false)
    {
    }

    void main() override
    {
        for (;;) {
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
        for (;;) {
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
    Uart::puts("\nPi1 hhuOS C64 - M0/M1 boot\n");

    OS::mm = &MMLinkedList::me();

    Scheduler::init();
    Scheduler::add(new ThreadA());
    Scheduler::add(new ThreadB());

    InterruptController::enable(SystemTimer::Irq);
    SystemTimer::init(1000);

    Scheduler::run();
}

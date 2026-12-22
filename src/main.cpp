#include "InterruptController.hpp"
#include "Scheduler.hpp"
#include "SystemTimer.hpp"
#include "Uart.hpp"

namespace {

void threadA()
{
    for (;;) {
        Uart::puts("[A] ");
        for (volatile uint32_t i = 0; i < 400000; ++i) {
        }
    }
}

void threadB()
{
    for (;;) {
        Uart::puts("[B] ");
        for (volatile uint32_t i = 0; i < 400000; ++i) {
        }
    }
}

} // namespace

extern "C" void kernel_main()
{
    Uart::init(115200);
    Uart::puts("\nPi1 hhuOS C64 - M0/M1 boot\n");

    Scheduler::init();
    Scheduler::create(threadA, "thread-a");
    Scheduler::create(threadB, "thread-b");

    InterruptController::enable(SystemTimer::Irq);
    SystemTimer::init(1000);

    __asm__ volatile("cpsie i" ::: "memory");
    Uart::puts("scheduler running\n");
}

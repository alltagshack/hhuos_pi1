#include "OS.hpp"
#include "kernel/InterruptController.hpp"
#include "kernel/SystemTimer.hpp"
#include "threads/Scheduler.hpp"

extern "C" uint32_t* irq_dispatch(uint32_t* currentSp)
{
    const uint32_t pending = InterruptController::pending();

    if ((pending & (1u << SystemTimer::Irq)) != 0) {
        SystemTimer::acknowledge();
        ++OS::systime;
        return Scheduler::switchover(currentSp);
    }

    return currentSp;
}

#include "InterruptController.hpp"
#include "Scheduler.hpp"
#include "SystemTimer.hpp"

extern "C" uint32_t* irq_dispatch(uint32_t* currentSp)
{
    const uint32_t pending = InterruptController::pending();

    if ((pending & (1u << SystemTimer::Irq)) != 0) {
        SystemTimer::acknowledge();
        return Scheduler::tick(currentSp);
    }

    return currentSp;
}

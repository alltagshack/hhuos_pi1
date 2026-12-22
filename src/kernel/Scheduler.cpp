#include "Scheduler.hpp"

Scheduler::Thread Scheduler::threads_[Scheduler::MaxThreads];
uint32_t Scheduler::stacks_[Scheduler::MaxThreads][Scheduler::StackWords];
int Scheduler::count_ = 0;
int Scheduler::current_ = 0;

/*
 * Initial context frame layout expected by the IRQ epilogue:
 *
 *   [sp + 56] SPSR_irq      (restored into CPSR by RFE)
 *   [sp + 52] LR_irq       (restored into PC by RFE)
 *   [sp + 48] LR_svc
 *   [sp + 44] r12
 *   ...
 *   [sp +  0] r0
 */
void Scheduler::init()
{
    count_ = 1;
    current_ = 0;
    threads_[0].sp = nullptr;
    threads_[0].entry = nullptr;
    threads_[0].name = "idle";
}

int Scheduler::create(void (*entry)(), const char* name)
{
    if (count_ >= MaxThreads) {
        return -1;
    }

    const int id = count_;
    Thread& thread = threads_[id];
    thread.entry = entry;
    thread.name = name;

    uint32_t* top = &stacks_[id][StackWords];
    uint32_t* sp = reinterpret_cast<uint32_t*>(
        reinterpret_cast<uint32_t>(top) & ~7u);

    *--sp = 0x53; /* SPSR: SVC mode, IRQ enabled, FIQ disabled */
    *--sp = reinterpret_cast<uint32_t>(entry); /* LR_irq -> start address */
    *--sp = 0;    /* LR_svc */
    for (int i = 0; i < 13; ++i) {
        *--sp = 0; /* r12 ... r0 */
    }

    thread.sp = sp;
    ++count_;
    return id;
}

uint32_t* Scheduler::tick(uint32_t* currentSp)
{
    threads_[current_].sp = currentSp;
    current_ = (current_ + 1) % count_;
    return threads_[current_].sp;
}

void Scheduler::yield()
{
    __asm__ volatile("cpsie i" ::: "memory");
    __asm__ volatile("wfi" ::: "memory");
}

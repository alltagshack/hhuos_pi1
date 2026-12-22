#include "threads/Scheduler.hpp"

#include "OS.hpp"
#include "devices/CPU.hpp"
#include "threads/Thread.hpp"

Queue<Thread> Scheduler::chain;
unsigned long Scheduler::_nextid;
Thread* Scheduler::_actual;
unsigned int Scheduler::_mode;

namespace {

/// Saved stack pointer of the boot/idle context.
uint32_t* idleSp = nullptr;

} // namespace

/*
 * Entry trampoline for a fresh thread. It runs on the new thread's stack and
 * receives the Thread pointer in r0 (restored from the initial context frame).
 */
void kickoff(Thread* thread)
{
    if (thread->_mode == Thread::MODE::co_fresh) {
        thread->_mode = Thread::MODE::co_young;
        Scheduler::_mode = Scheduler::MODE::PAUSE;
    } else {
        thread->_mode = Thread::MODE::young;
    }
    thread->start();
}

namespace {

/*
 * Build the initial context frame for a fresh thread:
 *
 *   [sp + 56] SPSR_irq      (restored into CPSR by RFE)
 *   [sp + 52] LR_irq        (restored into PC by RFE) -> kickoff
 *   [sp + 48] LR_svc
 *   [sp + 44] r12
 *   ...
 *   [sp +  0] r0           -> Thread pointer
 */
void setupFresh(Thread* thread)
{
    uint32_t* sp = thread->_stackPointer;

    *--sp = 0x53; /* SPSR: SVC mode, IRQ enabled, FIQ disabled */
    *--sp = reinterpret_cast<uint32_t>(kickoff);
    *--sp = 0; /* LR_svc */
    for (int i = 0; i < 13; ++i) {
        *--sp = 0; /* r12 ... r0 */
    }
    sp[0] = reinterpret_cast<uint32_t>(thread);
    thread->_stackPointer = sp;
}

} // namespace

void Scheduler::init()
{
    _mode = MODE::NON_INIT;
    _nextid = 1;
    _actual = nullptr;
    idleSp = nullptr;
}

void Scheduler::add(Thread* thread)
{
    snooze();
    chain.push(thread);
}

void Scheduler::kill(Thread* thread)
{
    thread->_mode = Thread::MODE::killed;
}

void Scheduler::kill(unsigned long tid)
{
    CPU::me().disable_int();

    Thread* it = chain.warp();
    for (unsigned long i = 0; i < chain.size(); ++i) {
        if (it->_id == tid) {
            it->_mode = Thread::MODE::killed;
            CPU::me().enable_int();
            return;
        }
        it = chain.warp();
    }

    CPU::me().enable_int();
}

bool Scheduler::exists(Thread* thread)
{
    snooze();

    Thread* it = chain.warp();
    for (unsigned long i = 0; i < chain.size(); ++i) {
        if (it->_id == thread->_id) {
            return true;
        }
        it = chain.warp();
    }
    return false;
}

void Scheduler::dump()
{
    Thread* it = chain.warp();
    for (unsigned long i = 0; i < chain.size(); ++i) {
        it->dump();
        it = chain.warp();
    }
}

uint32_t* Scheduler::switchover(uint32_t* currentSp)
{
    if (_mode == MODE::PREEMPT_BUT_PAUSE) {
        return currentSp;
    }

    if (_mode == MODE::PAUSE) {
        _mode = MODE::PREEMPT_BUT_PAUSE;
        return currentSp;
    }

    if (_mode == MODE::NON_INIT || chain.isEmpty()) {
        _actual = nullptr;
        return currentSp;
    }

    Thread* actual = _actual;

    /* Find the next runnable thread; drop killed threads at the chain head. */
    Thread* next = chain.first();
    while (next->_mode == Thread::MODE::killed) {
        chain.pop();
        delete next;

        if (chain.isEmpty()) {
            _actual = nullptr;
            return idleSp != nullptr ? idleSp : currentSp;
        }
        next = chain.first();
    }

    if (actual == nullptr) {
        /* First switch: the boot context becomes the idle context. */
        idleSp = currentSp;
    } else if (actual->_mode != Thread::MODE::killed) {
        actual->_stackPointer = currentSp;

        if (actual->_mode == Thread::MODE::young) {
            actual->_mode = Thread::MODE::normal;
        }
        if (actual->_mode == Thread::MODE::co_young) {
            actual->_mode = Thread::MODE::cooperate;
        }
    }

    if (next->_mode == Thread::MODE::fresh
        || next->_mode == Thread::MODE::co_fresh) {
        setupFresh(next);
    }

    _actual = next;
    chain.warp();

    if (next->_mode == Thread::MODE::cooperate) {
        _mode = MODE::PAUSE;
    }

    return next->_stackPointer;
}

void Scheduler::run()
{
    _mode = MODE::RUNNING;
    CPU::me().enable_int();

    for (;;) {
        CPU::me().wait();
    }
}

void Scheduler::snooze()
{
    uint32_t cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));

    /* Without enabled interrupts no scheduling event can happen. */
    if ((cpsr & (1u << 7)) != 0) {
        return;
    }

    const unsigned long now = OS::systime;
    while (OS::systime == now) {
    }
}

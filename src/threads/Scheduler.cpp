#include "Scheduler.hpp"

#include "OS.hpp"
#include "devices/CPU.hpp"
#include "kernel/Critical.hpp"
#include "threads/OYieldCall.hpp"
#include "threads/PauseCall.hpp"
#include "threads/Thread.hpp"
#include "threads/YieldCall.hpp"

Queue<Thread> Scheduler::chain;
unsigned long Scheduler::_nextid;
Thread* Scheduler::_actual;
unsigned int Scheduler::_mode;
volatile unsigned long Scheduler::switchCount = 0;

namespace {

/*
 * Entry trampoline for a fresh thread. It runs on the new thread's
 * stack and receives the Thread pointer in r0 (restored from the
 * initial context frame).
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

/*
 * Build the initial context frame for a fresh thread. It has the same
 * layout as the frame built by the exception entry in startup.S:
 *
 *   [15] SPSR       (restored into CPSR by RFE)
 *   [14] return addr (restored into PC by RFE) -> kickoff
 *   [13] lr
 *   [12] r12
 *   ...
 *   [ 0] r0         -> Thread pointer
 */
void setupFresh(Thread* thread)
{
    uint32_t* sp = thread->_stackPointer;

    *--sp = 0x53; /* SPSR: SVC mode, IRQ enabled, FIQ disabled */
    *--sp = reinterpret_cast<uint32_t>(kickoff);
    *--sp = 0; /* lr */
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

    YieldCall::me()->plugin();
    OYieldCall::me()->plugin();
    PauseCall::me()->plugin();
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
    CriticalSection critical;

    for (unsigned long i = 0; i < chain.size(); ++i) {
        Thread* it = chain.at(i);
        if (it != nullptr && it->_id == tid) {
            it->_mode = Thread::MODE::killed;
            return;
        }
    }
}

bool Scheduler::exists(Thread* thread)
{
    return exists(thread->_id);
}

bool Scheduler::exists(unsigned long tid)
{
    snooze();

    /*
     * The search must not touch the round robin order. The join loops
     * of the apps call exists() on every turn, and a warp() based
     * search rotates their own Foo threads behind the point where
     * switchover() would pick them - they then never get the CPU
     * again and the app never finishes.
     */
    CriticalSection critical;

    for (unsigned long i = 0; i < chain.size(); ++i) {
        Thread* it = chain.at(i);
        if (it != nullptr && it->_id == tid) {
            return true;
        }
    }
    return false;
}

void Scheduler::dump()
{
    CriticalSection critical;

    for (unsigned long i = 0; i < chain.size(); ++i) {
        Thread* it = chain.at(i);
        if (it != nullptr) {
            it->dump();
        }
    }
}

void Scheduler::switchover()
{
    if (_mode == MODE::PREEMPT_BUT_PAUSE) {
        return;
    }

    if (_mode == MODE::PAUSE) {
        _mode = MODE::PREEMPT_BUT_PAUSE;
        return;
    }

    if (_mode == MODE::NON_INIT || chain.isEmpty()) {
        _actual = nullptr;
        return;
    }

    Thread* actual = _actual;

    /* Find the next runnable thread; drop killed threads at the head. */
    Thread* next = chain.first();
    while (next->_mode == Thread::MODE::killed) {
        chain.pop();
        delete next;

        if (chain.isEmpty()) {
            _actual = nullptr;
            return;
        }
        next = chain.first();
    }

    if (actual != nullptr && actual->_mode != Thread::MODE::killed) {
        /* Save the context frame of the running thread. */
        actual->_stackPointer = OS::context;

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
    ++next->_switches;

    if (next->_mode == Thread::MODE::cooperate) {
        _mode = MODE::PAUSE;
    }

    /* The exception entry restores whatever OS::context points to. */
    OS::context = next->_stackPointer;
    ++switchCount;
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

#pragma once

#include <stdint.h>

#include "libs/Queue.hpp"
#include "threads/Thread.hpp"

/*
 * Scheduler (ported from the Pi4 project).
 *
 * The chain contains all scheduled threads. The actual running thread is
 * tracked in _actual; the boot context is represented by _actual == nullptr
 * until the first switch.
 */
namespace Scheduler {

/// The chain contains the scheduled threads.
extern Queue<Thread> chain;

/// Counter for thread ids.
extern unsigned long _nextid;

/// Makes it easy to access the actual running thread.
extern Thread* _actual;

/// Scheduler state.
enum MODE {
    NON_INIT = 0,
    RUNNING = 1,
    PAUSE = 2,
    PREEMPT_BUT_PAUSE = 3
};
extern unsigned int _mode;

/// Add a thread to the scheduler.
void add(Thread* thread);

/// Mark a thread to be killed and removed on the next switchover.
void kill(Thread* thread);

/// Search a thread by id and kill it.
void kill(unsigned long tid);

/// Check if a thread exists in the chain (id compare).
bool exists(Thread* thread);

/**
 * Called by the IRQ handler.
 * Saves the current stack pointer in the running thread and returns the
 * stack pointer of the next thread.
 */
uint32_t* switchover(uint32_t* currentSp);

/// Initial settings before adding threads and calling run().
void init();

/// Start scheduling (enables interrupts and enters the idle loop).
void run();

/// Run dump() for each thread in the chain.
void dump();

/// Busy wait for the next scheduling event.
void snooze();

} // namespace Scheduler

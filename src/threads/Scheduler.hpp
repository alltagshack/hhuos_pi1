#pragma once

#include <stdint.h>

#include "libs/Queue.hpp"
#include "threads/Thread.hpp"

/*
 * Scheduler (ported from the Pi4 project).
 *
 * The chain contains all scheduled threads. The actual running thread is
 * tracked in _actual; until the first switch it is nullptr, which means
 * the boot context (idle loop in Scheduler::run()) is running.
 *
 * Pi1 difference: the context frame of a thread lives on its own stack
 * and OS::context points to the frame of the currently dispatched
 * thread (the Pi1 counterpart of the os_regs array).
 */
namespace Scheduler {

/// The chain contains the scheduled threads.
extern Queue<Thread> chain;

/// A counter to give threads an id.
extern unsigned long _nextid;

/// Makes it easy to access the actual running Thread.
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

/// Mark a thread to be killed; it is removed on the next switchover.
void kill(Thread* thread);

/// Search a thread by id and kill it.
void kill(unsigned long tid);

/// Check if a thread exists in the chain (id compare).
bool exists(Thread* thread);

/**
 * Check if a thread with this id exists in the chain. For callers
 * that hold an id instead of a pointer: the pointer of a deleted
 * thread must not be dereferenced any more.
 */
bool exists(unsigned long tid);

/**
 * The switch-to-thread routine used by the PIT trigger and the calls
 * during an exception. It stores the frame of the running thread and
 * lets OS::context point to the frame of the next one.
 */
void switchover();

/// Some initial sets before adding Threads and run().
void init();

/// This starts the scheduling to work (enables interrupts, idle loop).
void run();

/// Run dump() for each thread in the chain.
void dump();

/// Busy wait for the next scheduling event.
void snooze();

/**
 * Number of executed context switches (only counting the switches that
 * really change OS::context). Reported by the shell command "ticks".
 */
extern volatile unsigned long switchCount;

} // namespace Scheduler

#pragma once

/*
 * Calls - a kind of software interrupt dispatcher (ported from the Pi4
 * project). It maps system call exceptions to assigned service routines.
 *
 * Pi1 difference: the ARMv6 does not provide the AArch64 ESR, so the
 * call id is taken from the svc instruction itself (see Calls.cpp).
 * The svc instruction is wrapped in push/pop lr, because taking an SVC
 * exception in SVC mode overwrites the banked link register.
 */

#include "ServiceRoutine.hpp"

#define breakpoint(NUMBER)                                              \
    asm volatile("push {lr}\n\t"                                         \
                 "svc %[flag]\n\t"                                       \
                 "pop {lr}"                                              \
                 ::[flag] "I"(0x40 + (NUMBER))                           \
                 : "memory", "cc")

namespace Calls {

enum ID {
    SYSINFO = 0, ///< Displays some system infos
    PAUSE = 1,   ///< stop Scheduler
    YIELD = 2,   ///< force Scheduler to switchover
    OYIELD = 3,  ///< optional Yield -> switchover if a preempt was stopped by a pause
    PS_DUMP = 4, ///< dump process list
    DUMMY0 = 5,
    DUMMY1 = 6
};

enum CONFIG {
    MAXCALLS = 7
};

struct Routine {
    bool isSet;
    ServiceRoutine* sr;
};

extern Routine callmap[];

/**
 * The id of the last decoded call (also for ids without a service
 * routine). Used by the bluescreen to show which call failed.
 */
extern unsigned int lastCallId;

/**
 * Number of executed calls. Together with Scheduler::switchCount the
 * shell command "ticks" shows how fast the system really runs.
 */
extern volatile unsigned long callCount;

/// Reset the call map.
void init();

/// Add a concrete service routine to the call map.
void assign(unsigned int callid, ServiceRoutine* sr);

/// Remove a service routine from the call map.
void unassign(unsigned int callid);

/**
 * Execute the trigger of an assigned routine.
 * Called from the SVC entry in startup.S.
 * @return false if there is no service routine for the call id
 */
bool report();

/// Trigger a system call (executes the svc instruction).
void calling(unsigned int callid);

} // namespace Calls

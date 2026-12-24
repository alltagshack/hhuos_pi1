#pragma once

#include <stdint.h>

/*
 * A Service Routine (ported from the Pi4 project).
 * Every device with an interrupt (or a system call) must implement
 * plugin() and trigger().
 *
 * Pi1 difference: the exception frame lives on the stack of the
 * interrupted thread and OS::context points to it. A routine that
 * performs a context switch (like the timer) simply lets the scheduler
 * update OS::context; the assembly exception entry restores whatever
 * OS::context points to.
 */
class ServiceRoutine {
public:
    int _id;

    ServiceRoutine() = default;
    ServiceRoutine(const ServiceRoutine& copy) = delete;
    ServiceRoutine& operator=(const ServiceRoutine& copy) = delete;

    virtual ~ServiceRoutine() = default;

    /// Add this routine to the dispatching system.
    virtual void plugin() = 0;

    /// Called by the dispatching system when the service is needed.
    virtual void trigger() = 0;
};

#pragma once

#include "exceptions/Calls.hpp"
#include "exceptions/ServiceRoutine.hpp"
#include "threads/Scheduler.hpp"

/**
 * Optional Yield.
 * Like YieldCall, but it only triggers the Scheduler if the Scheduler
 * was triggered by a "preempt" timer during a pause. It will never
 * un-pause a Scheduler that is just "pause" without a preempt before.
 *
 * A Calls::calling(Calls::ID::OYIELD) triggers this routine.
 */
class OYieldCall : public ServiceRoutine {
private:
    OYieldCall(const OYieldCall& copy) = delete;
    OYieldCall() = default;

public:
    enum CONFIG {
        ID = Calls::ID::OYIELD
    };

    /// Singleton: get the instance.
    static OYieldCall* me()
    {
        static OYieldCall instance;
        return &instance;
    }

    /// Add this service routine to the Calls.
    void plugin() override
    {
        Calls::assign(OYieldCall::CONFIG::ID, me());
    }

    /// The Calls::report() tries to trigger this service routine.
    void trigger() override
    {
        if (Scheduler::_mode == Scheduler::MODE::PREEMPT_BUT_PAUSE) {
            Scheduler::_mode = Scheduler::MODE::RUNNING;
            Scheduler::switchover();
        }
    }
};

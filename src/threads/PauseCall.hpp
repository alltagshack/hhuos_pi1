#pragma once

#include "exceptions/Calls.hpp"
#include "exceptions/ServiceRoutine.hpp"
#include "threads/Scheduler.hpp"

/**
 * CallRoutine to pause the Scheduler for an own (atomic) section.
 *
 * A Calls::calling(Calls::ID::PAUSE) triggers this routine.
 */
class PauseCall : public ServiceRoutine {
private:
    PauseCall(const PauseCall& copy) = delete;
    PauseCall() = default;

public:
    enum CONFIG {
        ID = Calls::ID::PAUSE
    };

    /// Singleton: get the instance.
    static PauseCall* me()
    {
        static PauseCall instance;
        return &instance;
    }

    /// Add this service routine to the Calls.
    void plugin() override
    {
        Calls::assign(PauseCall::CONFIG::ID, me());
    }

    /// The Calls::report() tries to trigger this service routine.
    void trigger() override
    {
        if (Scheduler::_mode != Scheduler::MODE::PREEMPT_BUT_PAUSE) {
            Scheduler::_mode = Scheduler::MODE::PAUSE;
        } /* else: let it still in mode PREEMPT_BUT_PAUSE */
    }
};

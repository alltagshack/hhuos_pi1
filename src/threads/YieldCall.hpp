#pragma once

#include "exceptions/Calls.hpp"
#include "exceptions/ServiceRoutine.hpp"
#include "threads/Scheduler.hpp"

/**
 * CallRoutine to force a switchover() by Scheduler.
 * Attention: a YIELD call is additional and does not guarantee a full
 * thread timespan. Waiting on a changing OS::systime may be a good
 * alternative.
 *
 * A Calls::calling(Calls::ID::YIELD) triggers this routine.
 */
class YieldCall : public ServiceRoutine {
private:
    YieldCall(const YieldCall& copy) = delete;
    YieldCall() = default;

public:
    enum CONFIG {
        ID = Calls::ID::YIELD
    };

    /// Singleton: get the instance.
    static YieldCall* me()
    {
        static YieldCall instance;
        return &instance;
    }

    /// Add this service routine to the Calls.
    void plugin() override
    {
        Calls::assign(YieldCall::CONFIG::ID, me());
    }

    /// The Calls::report() tries to trigger this service routine.
    void trigger() override
    {
        Scheduler::_mode = Scheduler::MODE::RUNNING;
        Scheduler::switchover();
    }
};

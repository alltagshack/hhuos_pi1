#pragma once

#include <stdint.h>

/*
 * Thread (ported from the Pi4 project).
 * Every app in the scheduler is a Thread.
 *
 * _stackPointer always points to the saved context frame on the thread's
 * own stack. On ARMv6 the frame is built by the IRQ entry code and by the
 * scheduler when a thread is started for the first time.
 */
class Thread {
public:
    enum MODE {
        fresh,     ///< Thread needs to be entered via kickoff()
        young,     ///< Thread enters start()
        normal,    ///< Thread has entered main()
        co_fresh,  ///< Cooperating thread, not started yet
        co_young,
        cooperate, ///< Entering this thread pauses the scheduler
        killed     ///< Marked to be deleted by the scheduler
    };

    MODE _mode;

    /// Thread id.
    unsigned long _id;
    /// Thread name.
    char* _name;
    /// Start time in scheduler ticks.
    unsigned long _time;

    /// Number of times this thread was scheduled (got the CPU).
    unsigned long _switches;

    /// Saved stack pointer (context frame).
    uint32_t* _stackPointer;
    /// Base of the allocated stack.
    uint32_t* _stack;

    static constexpr int MAXNAMELEN = 100;

    explicit Thread(bool cooperative = false);
    virtual ~Thread();

    /// Entry trampoline target: runs main() and then kills the thread.
    void start();

    /// The thread body.
    virtual void main() = 0;

    /// Human readable name.
    virtual char* name() = 0;

    /// Print thread information (for the shell/ps command).
    void dump();

private:
    Thread(const Thread& copy) = delete;
    Thread& operator=(const Thread& other) = delete;
};

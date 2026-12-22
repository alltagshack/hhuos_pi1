#pragma once

#include <stdint.h>

/*
 * Round-robin scheduler.
 *
 * Slot 0 is the boot context (idle thread); it is entered after kernel_main
 * returns into the boot WFI loop. Every other slot is created explicitly.
 *
 * A thread control block only stores a stack pointer. The complete CPU
 * context lives in a frame on the thread's own stack (see startup.S).
 */
class Scheduler {
public:
    static constexpr int MaxThreads = 8;
    static constexpr int StackWords = 2048; /* 8 KiB per thread */

    static void init();
    static int create(void (*entry)(), const char* name);

    /* Called from the IRQ handler; returns the stack pointer to restore. */
    static uint32_t* tick(uint32_t* currentSp);

    /* Wait for the next interrupt; the timer may switch to another thread. */
    static void yield();

private:
    struct Thread {
        uint32_t* sp;
        void (*entry)();
        const char* name;
    };

    static Thread threads_[MaxThreads];
    static uint32_t stacks_[MaxThreads][StackWords];
    static int count_;
    static int current_;
};

#pragma once

#include <stdint.h>

/*
 * Disables IRQs for the lifetime of the object and restores the previous
 * CPSR state afterwards. Only for use in thread context, never in an IRQ
 * handler.
 */
class CriticalSection {
public:
    CriticalSection()
    {
        uint32_t cpsr;
        __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
        __asm__ volatile("cpsid i" ::: "memory");
        cpsr_ = cpsr;
    }

    ~CriticalSection()
    {
        __asm__ volatile("msr cpsr_c, %0" ::"r"(cpsr_) : "memory");
    }

    CriticalSection(const CriticalSection&) = delete;
    CriticalSection& operator=(const CriticalSection&) = delete;

private:
    uint32_t cpsr_;
};

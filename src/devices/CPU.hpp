#pragma once

/*
 * CPU control (ported from the Pi4 project).
 */
class CPU {
public:
    static CPU& me()
    {
        static CPU instance;
        return instance;
    }

    /// Allow the core to react to interrupts.
    void enable_int()
    {
        __asm__ volatile("cpsie i" ::: "memory");
    }

    /// Mask interrupts.
    void disable_int()
    {
        __asm__ volatile("cpsid i" ::: "memory");
    }

    /// Wait for an exception event.
    void wait()
    {
        __asm__ volatile("wfi" ::: "memory");
    }

    /// Wait for an interrupt with interrupts enabled.
    void idle()
    {
        __asm__ volatile("cpsie i\n\twfi" ::: "memory");
    }

    /**
     * Halt the core until reset or power off: mask the interrupts and
     * wait forever (like _CPU_halt in the Pi4 project). Without the
     * mask a plain wfi would return on the next timer tick.
     */
    void halt()
    {
        __asm__ volatile("cpsid i" ::: "memory");
        for (;;) {
            __asm__ volatile("wfi" ::: "memory");
        }
    }

private:
    CPU() = default;
};

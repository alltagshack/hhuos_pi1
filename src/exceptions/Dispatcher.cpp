#include "Dispatcher.hpp"

#include "OS.hpp"
#include "Bluescreen.hpp"
#include "Calls.hpp"
#include "LIC.hpp"
#include "ServiceRoutine.hpp"

bool Dispatcher::isDispatching = false;

/*
 * Called from the IRQ entry in startup.S. The context frame of the
 * interrupted thread is handed over through OS::context, so a service
 * routine can trigger a context switch by letting the scheduler update
 * OS::context.
 */
extern "C" uint32_t* irq_dispatch(uint32_t* sp)
{
    OS::context = sp;
    Dispatcher::isDispatching = true;
    Dispatcher::dispatch();
    Dispatcher::isDispatching = false;
    return OS::context;
}

/*
 * Called from the SVC entry in startup.S (software interrupt / calls).
 */
extern "C" uint32_t* svc_dispatch(uint32_t* sp)
{
    OS::context = sp;
    Dispatcher::isDispatching = true;

    const bool success = Calls::report();
    if (success == false) {
        bluescreen(Bluescreen::DEBUG, Calls::lastCallId);
    }

    Dispatcher::isDispatching = false;
    return OS::context;
}

/*
 * Called from the prefetch/data abort vectors in startup.S.
 * The abort status registers are read in the vector itself.
 * The bluescreen may return (command q/n/t), then the exception entry
 * resumes the interrupted context.
 */
extern "C" uint32_t* abort_dispatch(uint32_t* sp, unsigned long type,
    uint32_t fault, uint32_t status)
{
    /*
     * The "fault" command switches SCTLR.A (alignment check) on to get a
     * data abort without an MMU. GCC generates double word accesses
     * (LDRD, e.g. for the 16 byte Font copy) that are only word aligned,
     * so with A set every one of them faults too and the system loops in
     * the bluescreen. The check is therefore switched off again right
     * here, before anything else runs.
     */
    if (type == Bluescreen::PREFETCH_ABORT || type == Bluescreen::DATA_ABORT) {
        uint32_t sctlr;
        __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
        sctlr &= ~0x2u;
        __asm__ volatile("mcr p15, 0, %0, c1, c0, 0" ::"r"(sctlr));
    }

    OS::context = sp;
    Dispatcher::isDispatching = true;

    bluescreen(type, fault, status);

    Dispatcher::isDispatching = false;
    return OS::context;
}

/* bss: initial pointers in the array are all 0 */
Dispatcher::Routine Dispatcher::map[Dispatcher::CONFIG::SERVICES];

void Dispatcher::init()
{
    for (unsigned int n = 0; n < Dispatcher::CONFIG::SERVICES; ++n) {
        Dispatcher::map[n].isSet = false;
    }
}

int Dispatcher::assign(uint32_t spi, ServiceRoutine* sr)
{
    for (unsigned int n = 0; n < Dispatcher::CONFIG::SERVICES; ++n) {
        if (Dispatcher::map[n].isSet == false) {
            Dispatcher::map[n].isSet = true;
            Dispatcher::map[n].spi = spi;
            Dispatcher::map[n].sr = sr;
            LIC::allow(spi);
            return static_cast<int>(n);
        }
    }
    /* todo: handle fail!! */
    return 6666;
}

void Dispatcher::unassign(int id)
{
    const uint32_t spi = Dispatcher::map[id].spi;
    Dispatcher::map[id].isSet = false;

    for (unsigned int n = 0; n < Dispatcher::CONFIG::SERVICES; ++n) {
        if (Dispatcher::map[n].isSet == true
            && Dispatcher::map[n].spi == spi) {
            /* an other service routine exists for this spi */
            return;
        }
    }
    /* no other service routine exists */
    LIC::forbid(spi);
}

bool Dispatcher::report(uint32_t spi)
{
    if (spi >= LIC::CONFIG::IRQS) {
        return false;
    }

    bool result = false;
    for (unsigned int n = 0; n < Dispatcher::CONFIG::SERVICES; ++n) {
        if (Dispatcher::map[n].isSet == true
            && Dispatcher::map[n].spi == spi) {
            Routine routine = Dispatcher::map[n];
            routine.sr->trigger();
            result = true;
        }
    }
    return result;
}

void Dispatcher::dispatch()
{
    uint32_t spi = LIC::pending();
    while (spi != LIC::CONFIG::SPURIOUS) {
        const bool success = Dispatcher::report(spi);
        if (success == false) {
            bluescreen(Bluescreen::IRQ, spi);
        }
        LIC::clear(spi);
        spi = LIC::pending();
    }
}

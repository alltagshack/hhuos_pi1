#include "Calls.hpp"

#include "OS.hpp"
#include "ServiceRoutine.hpp"

namespace {

/*
 * Execute a software interrupt with a constant call id.
 *
 * push/pop lr: taking an SVC exception while already in SVC mode
 * overwrites the banked link register, so it is saved on the thread
 * stack around the svc instruction.
 */
#define SVC_CALL(IDENT)                        \
    asm volatile("push {lr}\n\t"                \
                 "svc #" #IDENT "\n\t"          \
                 "pop {lr}"                     \
                 ::: "memory", "cc")

} // namespace

/* bss: initial pointers in the array are all 0 */
Calls::Routine Calls::callmap[Calls::CONFIG::MAXCALLS];
unsigned int Calls::lastCallId = 0;
volatile unsigned long Calls::callCount = 0;

void Calls::init()
{
    for (unsigned int n = 0; n < Calls::CONFIG::MAXCALLS; ++n) {
        Calls::callmap[n].isSet = false;
    }
}

void Calls::assign(unsigned int callid, ServiceRoutine* sr)
{
    Calls::callmap[callid].isSet = true;
    Calls::callmap[callid].sr = sr;
}

void Calls::unassign(unsigned int callid)
{
    Calls::callmap[callid].isSet = false;
}

bool Calls::report()
{
    ++callCount;

    /*
     * Frame layout of the SVC entry (see startup.S):
     *   [0..12] r0..r12, [13] lr, [14] return address, [15] SPSR
     * The call id is the immediate of the svc instruction, which is the
     * word in front of the return address.
     */
    const uint32_t returnAddress = OS::context[14];
    const uint32_t instruction =
        *reinterpret_cast<volatile uint32_t*>(returnAddress - 4);
    const unsigned int callid = instruction & 0x00FFFFFF;

    lastCallId = callid;

    if (callid >= Calls::CONFIG::MAXCALLS) {
        return false;
    }

    const Calls::Routine routine = Calls::callmap[callid];
    if (routine.isSet == false) {
        return false;
    }

    routine.sr->trigger();
    return true;
}

void Calls::calling(unsigned int callid)
{
    switch (callid) {
    case Calls::ID::SYSINFO:
        SVC_CALL(0);
        break;
    case Calls::ID::PAUSE:
        SVC_CALL(1);
        break;
    case Calls::ID::YIELD:
        SVC_CALL(2);
        break;
    case Calls::ID::OYIELD:
        SVC_CALL(3);
        break;
    case Calls::ID::PS_DUMP:
        SVC_CALL(4);
        break;
    case Calls::ID::DUMMY0:
        SVC_CALL(5);
        break;
    case Calls::ID::DUMMY1:
        SVC_CALL(6);
        break;
    default:
        break;
    }
}

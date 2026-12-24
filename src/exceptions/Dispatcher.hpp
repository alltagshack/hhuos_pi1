#pragma once

#include <stdint.h>

#include "ServiceRoutine.hpp"

/*
 * Interrupt dispatcher (ported from the Pi4 project).
 *
 * Every ISR registers itself with assign(). The assembly exception entry
 * calls irq_dispatch()/svc_dispatch(), which hand over the context frame
 * of the interrupted thread (OS::context) and restore whatever
 * OS::context points to afterwards.
 *
 * https://github.com/rust-embedded/rust-raspberrypi-OS-tutorials/tree/master/13_exceptions_part2_peripheral_IRQs
 */
extern "C" uint32_t* irq_dispatch(uint32_t* sp);
extern "C" uint32_t* svc_dispatch(uint32_t* sp);
extern "C" uint32_t* abort_dispatch(uint32_t* sp, unsigned long type,
    uint32_t fault, uint32_t status);

namespace Dispatcher {

/// True while the dispatcher runs (used by the heap critical sections).
extern bool isDispatching;

enum CONFIG {
    SERVICES = 10 ///< max number of assignable service routines
};

enum TYPES {
    FIQ = 0,
    IRQ = 1,
    SERROR = 2,
    DEBUG = 3
};

struct Routine {
    bool isSet;
    unsigned int spi;
    ServiceRoutine* sr;
};

extern Routine map[];

/// Reset the map.
void init();

/// Add an ISR for the given interrupt line. Returns the id.
int assign(uint32_t spi, ServiceRoutine* sr);

/// Remove an ISR and mask the line if no other ISR uses it.
void unassign(int id);

/// Trigger all routines of an interrupt line. False if none is assigned.
bool report(uint32_t spi);

/// Scan the LIC and report every pending interrupt.
void dispatch();

} // namespace Dispatcher

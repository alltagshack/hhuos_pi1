#pragma once

#include <stdint.h>

class MM;

/*
 * Global OS objects and values.
 */
namespace OS {
    /// Scheduler ticks since boot (1 tick = 1 ms).
    extern volatile unsigned long systime;

    /// The active memory manager.
    extern MM* mm;
}

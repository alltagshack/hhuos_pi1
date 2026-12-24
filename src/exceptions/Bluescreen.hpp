#pragma once

/*
 * Bluescreen (ported from the Pi4 project).
 * Prints the exception type and the saved context and halts the system.
 */

namespace Bluescreen {

enum TYPE {
    FIQ = 0,
    IRQ = 1,
    SERROR = 2,
    DEBUG = 3,           ///< software interrupt without a service routine
    PREFETCH_ABORT = 4,
    DATA_ABORT = 5
};

} // namespace Bluescreen

extern "C" void bluescreen(unsigned long type, unsigned long code);

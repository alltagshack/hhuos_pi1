#pragma once

/*
 * Bluescreen (ported from the Pi4 project).
 *
 * The bluescreen renders into the second half of the (double height)
 * virtual framebuffer, so the normal application output stays visible:
 * VESA::offset(_yres) switches the display between the two images.
 *
 * It offers a serial control menu (base, memory navigation, stack view,
 * quit/next, reset, power off, process snapshot) like the Pi4 version.
 *
 * The registers differ between the architectures:
 *   Pi4 (AArch64): x0..x30, ESR, SPSR, FAR
 *   Pi1 (ARMv6):   r0..r12, lr, pc, spsr, DFAR/DFSR or IFAR/IFSR
 */

namespace Bluescreen {

enum TYPE {
    FIQ = 0,
    IRQ = 1,
    SERROR = 2,
    DEBUG = 3,           ///< software interrupt (call) without a service routine
    PREFETCH_ABORT = 4,
    DATA_ABORT = 5
};

} // namespace Bluescreen

/**
 * Show the bluescreen and wait for a serial command.
 *
 * @param type  one of Bluescreen::TYPE
 * @param code  IRQ: interrupt line, DEBUG: call id, abort: fault address
 * @param status abort status register (DFSR/IFSR), 0 otherwise
 * @return true if the user decided to resume execution (q/n/t)
 */
extern "C" bool bluescreen(unsigned long type, unsigned long code,
    unsigned long status = 0);

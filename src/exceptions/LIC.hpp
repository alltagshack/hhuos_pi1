#pragma once

#include <stdint.h>

#include "ServiceRoutine.hpp"

/*
 * Legacy Interrupt Controller (LIC) of the BCM2835.
 * The flat IRQ numbers are:
 *   0..31   IRQ0 (ARM side: ARM timer, ... )
 *   32..63  IRQ1 (system timers 32..35, ... , GPIO 49/50, ...)
 *   64..71  IRQ2
 *
 * This is the Pi1 counterpart of the GIC in the Pi4 project.
 */
namespace LIC {

enum CONFIG {
    IRQS = 72,       ///< number of usable interrupt lines
    SPURIOUS = 1023  ///< returned by pending() if nothing is pending
};

/// Forward all enabled interrupts to the ARM core.
void init();

/// Allow an interrupt line.
void allow(uint32_t irq);

/// Forbid an interrupt line.
void forbid(uint32_t irq);

/// Return the number of the lowest pending and enabled interrupt.
uint32_t pending();

/**
 * Clear an interrupt in the controller.
 * Most BCM2835 sources are acknowledged in the device itself, so this
 * is a no-op (like the GIC::clear() counterpart does its own work).
 */
void clear(uint32_t irq);

} // namespace LIC

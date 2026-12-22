#pragma once

#include <stdint.h>

/*
 * BCM2835 legacy interrupt controller (LIC).
 */
class InterruptController {
public:
    static void enable(uint32_t irq);
    static void disable(uint32_t irq);
    static uint32_t pending();
};

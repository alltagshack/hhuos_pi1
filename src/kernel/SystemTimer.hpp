#pragma once

#include <stdint.h>

/*
 * BCM2835 system timer (1 MHz free running counter) with compare channel 3
 * used as the scheduler tick.
 */
class SystemTimer {
public:
    static constexpr uint32_t Irq = 3;

    static void init(uint32_t frequency);
    static void acknowledge();

    static uint32_t ticks();
    static uint32_t microseconds();
};

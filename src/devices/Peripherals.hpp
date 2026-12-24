#pragma once

#include <stdint.h>

/*
 * Peripheral addresses for the BCM2835 (Raspberry Pi 1).
 * Ported from the Pi4 project (Peripherals.hpp); BASE is the Pi1 value.
 * Most information comes from the BCM2835 ARM Peripherals document.
 */
namespace Peripherals {

enum ADDR : uint32_t {
    BASE = 0x20000000, ///< Pi1

    /// System timer (not the ARM core timers).
    PIT = BASE + 0x3000,

    /// Legacy interrupt controller (LIC). Catches the VideoCore IRQs
    /// 32..71 as well (0..3 of IRQ1 are the 4 system timers).
    LIC = BASE + 0xB200,

    /// ARM core SP804 alike timers (depend on power modes and clock).
    ARMTIMERS = BASE + 0xB400,

    GPU_MBOX = BASE + 0xB880, ///< VideoCore mailbox
    DMA = BASE + 0x07000,
    POWER = BASE + 0x100000,  ///< Power management
    CM = BASE + 0x101000,     ///< Clock manager (PWM audio)
    RND = BASE + 0x104000,    ///< Random number generator
    GPIO = BASE + 0x200000,   ///< GPIO controller
    UART0 = BASE + 0x201000,  ///< UART0 (GPIO 14,15, PL011)
    UART3 = BASE + 0x201600,  ///< UART3 (GPIO 4,5, PL011)
    UART1 = BASE + 0x215000,  ///< UART1 (GPIO 14,15, AUX mini UART)
    EXTSTORE = BASE + 0x300000 ///< External mass media controller (SD)
};

inline uint32_t read32(uint32_t address)
{
    return *reinterpret_cast<volatile uint32_t*>(address);
}

inline void write32(uint32_t address, uint32_t value)
{
    *reinterpret_cast<volatile uint32_t*>(address) = value;
}

inline void writeTo(uint32_t address, uint32_t mask, uint32_t shift, uint32_t value)
{
    uint32_t content = read32(address);
    content &= ~(mask << shift);
    content |= (value & mask) << shift;
    write32(address, content);
}

} // namespace Peripherals

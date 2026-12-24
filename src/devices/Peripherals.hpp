#pragma once

#include <stdint.h>

#include "Mmio.hpp"

/*
 * Peripheral base addresses and helpers for the BCM2835 (Pi1).
 * Ported from the Pi4 project (Peripherals.hpp) for ARMv6.
 */
namespace Peripherals {

enum ADDR : uint32_t {
    BASE     = 0x20000000,
    GPU_MBOX = BASE + 0xB880
};

inline uint32_t read32(uint32_t address)
{
    return mmio::read(address);
}

inline void write32(uint32_t address, uint32_t value)
{
    mmio::write(address, value);
}

} // namespace Peripherals

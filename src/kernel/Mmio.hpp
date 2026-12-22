#pragma once

#include <stdint.h>

namespace mmio {

inline void write(uint32_t address, uint32_t value)
{
    *reinterpret_cast<volatile uint32_t*>(address) = value;
}

inline uint32_t read(uint32_t address)
{
    return *reinterpret_cast<volatile uint32_t*>(address);
}

} // namespace mmio

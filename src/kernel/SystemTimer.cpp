#include "SystemTimer.hpp"

#include "Mmio.hpp"

namespace {

constexpr uint32_t TimerCs  = 0x20003000;
constexpr uint32_t TimerClo = 0x20003004;
constexpr uint32_t TimerC3  = 0x20003018;

uint32_t interval = 1000;
volatile uint32_t tickCount = 0;

} // namespace

void SystemTimer::init(uint32_t frequency)
{
    interval = 1000000 / frequency;

    mmio::write(TimerCs, 1u << Irq);
    mmio::write(TimerC3, mmio::read(TimerClo) + interval);
}

void SystemTimer::acknowledge()
{
    mmio::write(TimerCs, 1u << Irq);
    mmio::write(TimerC3, mmio::read(TimerClo) + interval);
    ++tickCount;
}

uint32_t SystemTimer::ticks()
{
    return tickCount;
}

uint32_t SystemTimer::microseconds()
{
    return mmio::read(TimerClo);
}

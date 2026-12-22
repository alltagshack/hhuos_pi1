#include "InterruptController.hpp"

#include "Mmio.hpp"

namespace {

constexpr uint32_t IrqPending1 = 0x2000B204;
constexpr uint32_t IrqEnable1  = 0x2000B210;
constexpr uint32_t IrqDisable1 = 0x2000B21C;

} // namespace

void InterruptController::enable(uint32_t irq)
{
    const uint32_t mask = 1u << irq;
    mmio::write(IrqEnable1, mmio::read(IrqEnable1) | mask);
}

void InterruptController::disable(uint32_t irq)
{
    mmio::write(IrqDisable1, 1u << irq);
}

uint32_t InterruptController::pending()
{
    return mmio::read(IrqPending1);
}

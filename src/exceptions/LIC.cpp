#include "LIC.hpp"

#include "devices/Peripherals.hpp"

namespace {

constexpr uint32_t Pending0 = Peripherals::ADDR::LIC + 0x00;
constexpr uint32_t Pending1 = Peripherals::ADDR::LIC + 0x04;
constexpr uint32_t Pending2 = Peripherals::ADDR::LIC + 0x08;

constexpr uint32_t Enable1 = Peripherals::ADDR::LIC + 0x10;
constexpr uint32_t Enable2 = Peripherals::ADDR::LIC + 0x14;
constexpr uint32_t Enable0 = Peripherals::ADDR::LIC + 0x18;

constexpr uint32_t Disable1 = Peripherals::ADDR::LIC + 0x1C;
constexpr uint32_t Disable2 = Peripherals::ADDR::LIC + 0x20;
constexpr uint32_t Disable0 = Peripherals::ADDR::LIC + 0x24;

struct Bank {
    uint32_t pending;
    uint32_t enable;
    uint32_t disable;
    uint32_t offset;
};

const Bank banks[3] = {
    { Pending0, Enable0, Disable0, 0 },
    { Pending1, Enable1, Disable1, 32 },
    { Pending2, Enable2, Disable2, 64 }
};

} // namespace

void LIC::init()
{
    /* Mask everything; the devices enable their own line in plugin(). */
    Peripherals::write32(Disable0, 0xFFFFFFFF);
    Peripherals::write32(Disable1, 0xFFFFFFFF);
    Peripherals::write32(Disable2, 0xFFFFFFFF);
}

void LIC::allow(uint32_t irq)
{
    if (irq >= CONFIG::IRQS) {
        return;
    }
    const Bank& bank = banks[irq / 32];
    Peripherals::write32(bank.enable, 1u << (irq % 32));
}

void LIC::forbid(uint32_t irq)
{
    if (irq >= CONFIG::IRQS) {
        return;
    }
    const Bank& bank = banks[irq / 32];
    Peripherals::write32(bank.disable, 1u << (irq % 32));
}

uint32_t LIC::pending()
{
    for (const Bank& bank : banks) {
        /*
         * The pending registers also show disabled sources, so they are
         * masked with the enable register of the bank.
         */
        const uint32_t bits =
            Peripherals::read32(bank.pending) & Peripherals::read32(bank.enable);

        if (bits != 0) {
            for (uint32_t bit = 0; bit < 32; ++bit) {
                if ((bits & (1u << bit)) != 0) {
                    return bank.offset + bit;
                }
            }
        }
    }
    return CONFIG::SPURIOUS;
}

void LIC::clear(uint32_t)
{
    /* The device itself acknowledges its interrupt (see trigger()). */
}

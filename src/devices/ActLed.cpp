#include "ActLed.hpp"

#include "Peripherals.hpp"

namespace {

/* GPIO16 sits in GPFSEL1 (GPIO 10..19) in bits 18..20. */
constexpr uint32_t GPFSEL1 = Peripherals::ADDR::GPIO + 0x04;
constexpr uint32_t GPSET0  = Peripherals::ADDR::GPIO + 0x1C;
constexpr uint32_t GPCLR0  = Peripherals::ADDR::GPIO + 0x28;
constexpr uint32_t LED     = 1u << 16;

/* The system timer runs at 1 MHz, so the timing does not depend on the
 * CPU speed or on the caches, which are still off this early. */
constexpr uint32_t CLO     = Peripherals::ADDR::PIT + 0x04;

void waitUs(uint32_t us)
{
    const uint32_t start = Peripherals::read32(CLO);
    while (static_cast<uint32_t>(Peripherals::read32(CLO) - start) < us) {
    }
}

} // namespace

void actLedPulse(unsigned ms)
{
    /* GPIO16 = output (function 001), left that way afterwards. */
    const uint32_t fsel = Peripherals::read32(GPFSEL1);
    Peripherals::write32(GPFSEL1, (fsel & ~(7u << 18)) | (1u << 18));

    Peripherals::write32(GPSET0, LED);
    waitUs(ms * 1000u);
    /* Resting state: LED off.  If the board's LED turns out to be
     * active low this reads as "on", the pulse is a change either way. */
    Peripherals::write32(GPCLR0, LED);
}

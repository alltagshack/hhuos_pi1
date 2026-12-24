#include "GpuMbox.hpp"

/*
 * The buffer must be 16-byte aligned as only the upper 28 bits of the
 * address can be passed via the mailbox to the GPU.
 */
volatile uint32_t __attribute__((aligned(16))) GpuMbox::_callBuffer[40];

bool GpuMbox::call(uint8_t channel)
{
    /* 28-bit address (MSB) and 4-bit channel value (LSB). */
    const uint32_t reqBuffer =
        (reinterpret_cast<uint32_t>(_callBuffer) & ~0xFu) | (channel & 0xFu);

    /*
     * Bounded waits: without a VideoCore (or in an emulator) the mailbox
     * may never answer and the kernel must not hang forever.
     */
    uint32_t timeout = 1000000;
    while ((Peripherals::read32(ADDR::STATUS) & FLAG::FULL) && --timeout != 0) {
    }
    if (timeout == 0) {
        return false;
    }

    Peripherals::write32(ADDR::WRITE, reqBuffer);

    while (timeout-- != 0) {
        if ((Peripherals::read32(ADDR::STATUS) & FLAG::EMPTY) != 0) {
            continue;
        }

        /* Is it a reply to our message? */
        if (reqBuffer == Peripherals::read32(ADDR::READ)) {
            return _callBuffer[1] == FLAG::RESPONSE;
        }
    }

    return false;
}

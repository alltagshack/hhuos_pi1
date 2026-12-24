#include "UART0.hpp"

#include "Critical.hpp"
#include "Peripherals.hpp"

namespace {

/* Mailbox message: set the UART clock to 3 MHz. */
volatile uint32_t clockMessage[9] __attribute__((aligned(16))) = {
    9 * 4, 0, 0x38002, 12, 8, 2, UART0::CONFIG::CLOCK, 0, 0
};

constexpr uint32_t MboxBase = Peripherals::ADDR::GPU_MBOX;
constexpr uint32_t MboxStatus = MboxBase + 0x18;
constexpr uint32_t MboxWrite = MboxBase + 0x20;
constexpr uint32_t MboxFull = 0x80000000;
constexpr uint32_t MboxEmpty = 0x40000000;

void wait(uint32_t count)
{
    while (count-- > 0) {
    }
}

} // namespace

UART0::UART0()
{
    Peripherals::write32(REGISTER::CONTROL, 0);

    requestClock();
    configureGpio();

    Peripherals::write32(REGISTER::IRQ_CLEAR, 0x7FF);

    /* divisor = 4 * clock / baud = IBRD * 64 + FBRD (115200 baud) */
    const uint32_t divisor = (4 * CONFIG::CLOCK) / 115200;
    Peripherals::write32(REGISTER::INTEGER_BAUD_RATE_DIVISOR, divisor >> 6);
    Peripherals::write32(REGISTER::FRACTAL_BAUD_RATE_DIVISOR, divisor & 0x3F);

    /* Enable FIFOs, 8 bit, 1 stop bit, no parity. */
    Peripherals::write32(REGISTER::LINE_CONTROL,
        (1u << 6) | (1u << 5) | (1u << 4));
    /* Enable TX, RX and the UART itself. */
    Peripherals::write32(REGISTER::CONTROL, (1u << 9) | (1u << 8) | (1u << 0));
}

void UART0::configureGpio()
{
    constexpr uint32_t GpioFsel1 = Peripherals::ADDR::GPIO + 0x04;
    constexpr uint32_t GpioPud = Peripherals::ADDR::GPIO + 0x94;
    constexpr uint32_t GpioPudClk0 = Peripherals::ADDR::GPIO + 0x98;

    uint32_t value = Peripherals::read32(GpioFsel1);
    value &= ~((7u << 12) | (7u << 15));
    value |= (4u << 12) | (4u << 15); /* ALT0 for GPIO14/15 */
    Peripherals::write32(GpioFsel1, value);

    /* Disable pull-up/down on GPIO14/15. */
    Peripherals::write32(GpioPud, 0);
    wait(150);
    Peripherals::write32(GpioPudClk0, (1u << 14) | (1u << 15));
    wait(150);
    Peripherals::write32(GpioPudClk0, 0);
}

void UART0::requestClock()
{
    const uint32_t request =
        (reinterpret_cast<uint32_t>(clockMessage) & ~0xFu) | 8u;

    /*
     * Bounded waits: without a VideoCore (or in an emulator) the mailbox
     * may never answer and the kernel must not hang forever.
     */
    uint32_t timeout = 1000000;
    while ((Peripherals::read32(MboxStatus) & MboxFull) && --timeout != 0) {
    }
    if (timeout == 0) {
        return;
    }

    Peripherals::write32(MboxWrite, request);

    timeout = 1000000;
    while ((Peripherals::read32(MboxStatus) & MboxEmpty) && --timeout != 0) {
    }
}

void UART0::write(const char* buffer)
{
    CriticalSection guard;
    while (*buffer != '\0') {
        const char c = *buffer++;
        if (c == '\n') {
            /* terminals expect a carriage return before the line feed */
            write(static_cast<unsigned char>('\r'));
        }
        write(static_cast<unsigned char>(c));
    }
}

void UART0::write(unsigned char ch)
{
    /*
     * Bounded wait: a dead or missing UART must not hang the kernel,
     * especially not the bluescreen, which has to run in the error case.
     * A live UART drains one FIFO slot in far less time than this.
     */
    uint32_t timeout = 200000;
    while ((Peripherals::read32(REGISTER::FLAG) & (1u << 5)) != 0) {
        if (--timeout == 0) {
            return; // give up instead of blocking forever
        }
    }
    Peripherals::write32(REGISTER::DATA, ch);
}

unsigned char UART0::read()
{
    while (!readReady()) {
    }
    return static_cast<unsigned char>(
        Peripherals::read32(REGISTER::DATA) & 0xFF);
}

bool UART0::readReady()
{
    return (Peripherals::read32(REGISTER::FLAG) & (1u << 4)) == 0;
}

bool UART0::writeReady()
{
    return (Peripherals::read32(REGISTER::FLAG) & (1u << 5)) == 0;
}

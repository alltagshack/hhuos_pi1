#include "Uart.hpp"

#include "Critical.hpp"
#include "Mmio.hpp"

namespace {

constexpr uint32_t UartBase = 0x20201000;
constexpr uint32_t UartDr   = UartBase + 0x00;
constexpr uint32_t UartFr   = UartBase + 0x18;
constexpr uint32_t UartIbrd = UartBase + 0x24;
constexpr uint32_t UartFbrd = UartBase + 0x28;
constexpr uint32_t UartLcrh = UartBase + 0x2C;
constexpr uint32_t UartCr   = UartBase + 0x30;
constexpr uint32_t UartIcr  = UartBase + 0x44;

constexpr uint32_t GpioBase    = 0x20200000;
constexpr uint32_t GpioFsel1   = GpioBase + 0x04;
constexpr uint32_t GpioPud     = GpioBase + 0x94;
constexpr uint32_t GpioPudClk0 = GpioBase + 0x98;

constexpr uint32_t MboxBase   = 0x2000B880;
constexpr uint32_t MboxStatus = MboxBase + 0x18;
constexpr uint32_t MboxWrite  = MboxBase + 0x20;

constexpr uint32_t MboxFull  = 0x80000000;
constexpr uint32_t MboxEmpty = 0x40000000;

constexpr uint32_t UartClock = 3000000;

/* Mailbox message: set the UART clock to 3 MHz. */
volatile uint32_t clockMessage[9] __attribute__((aligned(16))) = {
    9 * 4, 0, 0x38002, 12, 8, 2, UartClock, 0, 0
};

void wait(volatile uint32_t count)
{
    while (count-- > 0) {
    }
}

} // namespace

void Uart::init(uint32_t baud)
{
    mmio::write(UartCr, 0);

    requestClock();
    configureGpio();

    mmio::write(UartIcr, 0x7FF);

    /* divisor = 4 * clock / baud = IBRD * 64 + FBRD */
    const uint32_t divisor = (4 * UartClock) / baud;
    mmio::write(UartIbrd, divisor >> 6);
    mmio::write(UartFbrd, divisor & 0x3F);

    /* Enable FIFOs, 8 bit, 1 stop bit, no parity. */
    mmio::write(UartLcrh, (1u << 6) | (1u << 5) | (1u << 4));
    /* Enable TX, RX and the UART itself. */
    mmio::write(UartCr, (1u << 9) | (1u << 8) | (1u << 0));
}

void Uart::configureGpio()
{
    uint32_t value = mmio::read(GpioFsel1);
    value &= ~((7u << 12) | (7u << 15));
    value |= (4u << 12) | (4u << 15); /* ALT0 for GPIO14/15 */
    mmio::write(GpioFsel1, value);

    /* Disable pull-up/down on GPIO14/15. */
    mmio::write(GpioPud, 0);
    wait(150);
    mmio::write(GpioPudClk0, (1u << 14) | (1u << 15));
    wait(150);
    mmio::write(GpioPudClk0, 0);
}

void Uart::requestClock()
{
    const uint32_t request =
        (reinterpret_cast<uint32_t>(clockMessage) & ~0xFu) | 8u;

    /* Bounded waits: the mailbox is not emulated everywhere (e.g. QEMU). */
    uint32_t timeout = 1000000;
    while ((mmio::read(MboxStatus) & MboxFull) && --timeout != 0) {
    }
    if (timeout == 0) {
        return;
    }

    mmio::write(MboxWrite, request);

    timeout = 1000000;
    while ((mmio::read(MboxStatus) & MboxEmpty) && --timeout != 0) {
    }
}

void Uart::putc(char c)
{
    while (mmio::read(UartFr) & (1u << 5)) {
    }
    mmio::write(UartDr, static_cast<uint32_t>(static_cast<uint8_t>(c)));
}

void Uart::puts(const char* text)
{
    CriticalSection guard;
    while (*text != '\0') {
        putc(*text++);
    }
}

void Uart::putHex(uint32_t value)
{
    CriticalSection guard;
    static const char digits[] = "0123456789ABCDEF";
    puts("0x");
    for (int shift = 28; shift >= 0; shift -= 4) {
        putc(digits[(value >> shift) & 0xF]);
    }
}

void Uart::putDec(uint32_t value)
{
    CriticalSection guard;
    char buffer[10];
    int index = 0;

    if (value == 0) {
        putc('0');
        return;
    }

    while (value > 0) {
        buffer[index++] = static_cast<char>('0' + (value % 10));
        value /= 10;
    }

    while (index > 0) {
        putc(buffer[--index]);
    }
}

bool Uart::rxReady()
{
    return (mmio::read(UartFr) & (1u << 4)) == 0;
}

char Uart::getc()
{
    while (!rxReady()) {
    }
    return static_cast<char>(mmio::read(UartDr) & 0xFF);
}

#include "PIT.hpp"

#include "OS.hpp"
#include "devices/Peripherals.hpp"
#include "exceptions/Dispatcher.hpp"
#include "threads/Scheduler.hpp"

int PIT::interval()
{
    return PIT::_timerInterval;
}

void PIT::intervalSet(unsigned int us, unsigned int usDelay)
{
    /* The system timer counts in 1 us steps. */
    _timerInterval = us;
    comparatorSet(counter() + us + usDelay);
}

bool PIT::delay(unsigned int ms)
{
    const unsigned int ticks = (ms * 1000) / interval();
    if (ticks == 0) {
        return false;
    }
    const unsigned long target = OS::systime + ticks;
    while (OS::systime < target) {
    }
    return true;
}

void PIT::stampToTime(unsigned long long ti, char* str)
{
    const int h = static_cast<int>(ti / 360000ULL);
    str[0] = (h < 10) ? '0' : static_cast<char>('0' + (h / 10));
    str[1] = static_cast<char>('0' + (h - (h / 10) * 10));
    str[2] = ':';

    const int m = static_cast<int>(ti / 6000ULL) - (h * 60);
    str[3] = (m < 10) ? '0' : static_cast<char>('0' + (m / 10));
    str[4] = static_cast<char>('0' + (m - (m / 10) * 10));
    str[5] = ':';

    const int s = static_cast<int>(ti / 100ULL) - h * 3600 - m * 60;
    str[6] = (s < 10) ? '0' : static_cast<char>('0' + (s / 10));
    str[7] = static_cast<char>('0' + (s - (s / 10) * 10));
    str[8] = '\0';
}

unsigned int PIT::counter()
{
    const unsigned int hi = Peripherals::read32(PIT::ADDR::HIGH);
    unsigned int lo = Peripherals::read32(PIT::ADDR::LOW);
    /* repeat if the high word changed during the read */
    if (hi != Peripherals::read32(PIT::ADDR::HIGH)) {
        lo = Peripherals::read32(PIT::ADDR::LOW);
    }
    return lo;
}

unsigned int PIT::comparator()
{
    return Peripherals::read32(PIT::CONFIG::COMPAREADDR);
}

void PIT::comparatorSet(unsigned int val)
{
    Peripherals::write32(PIT::CONFIG::COMPAREADDR, val);
}

void PIT::statusClear()
{
    Peripherals::write32(PIT::ADDR::STATUS, 1u << PIT::CONFIG::MASKBIT);
}

void PIT::plugin()
{
    intervalSet(CONFIG::INTERVALL);
    _id = Dispatcher::assign(PIT::CONFIG::SPI, me());
    statusClear();
}

void PIT::trigger()
{
    /* Every 10 ms the system time increments. */
    OS::systime++;
    Scheduler::switchover();

    const unsigned int nextval =
        Peripherals::read32(PIT::ADDR::LOW) + _timerInterval;
    comparatorSet(nextval);
    statusClear();
}

#include "PIT.hpp"

#include "OS.hpp"
#include "devices/Peripherals.hpp"
#include "exceptions/Dispatcher.hpp"
#include "threads/Scheduler.hpp"

int PIT::interval()
{
    /* The granularity of OS::systime, not the comparator interval. */
    return PIT::CONFIG::INTERVALL;
}

void PIT::intervalSet(unsigned int us, unsigned int usDelay)
{
    /* The system timer counts in 1 us steps. */
    _timerInterval = us;
    _nextCompare = counter() + us + usDelay;
    _nextCompare = comparatorArm(_nextCompare, us + usDelay);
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

unsigned int PIT::comparatorArm(unsigned int value, unsigned int interval)
{
    /*
     * QEMU evaluates the match delay when the write is processed:
     * delay = value - now as a 32 bit subtraction. If the host
     * deschedules this thread between reading the counter and that
     * moment, the arm is already in the past, the delay wraps to
     * about 71 minutes and the PIT stays silent until the counter
     * wraps (ticks/s: 0, the whole system freezes). A fresh reading
     * after the write finds that case and takes a full interval from
     * now; three attempts make a repeat practically impossible.
     */
    for (unsigned int tries = 0; tries < 3; ++tries) {
        comparatorSet(value);
        const unsigned int after = counter();
        if (static_cast<int>(after - value) < 0) {
            return value;
        }
        value = after + interval;
    }
    return value;
}

void PIT::statusClear()
{
    Peripherals::write32(PIT::ADDR::STATUS, 1u << PIT::CONFIG::MASKBIT);
}

void PIT::plugin()
{
    /*
     * Acknowledge before arming: a match that fires in the window
     * between the arm and the statusClear below would be cleared away
     * with it and the PIT would be silent from the start.
     */
    statusClear();
    /*
     * The comparator runs at the scheduler preemption rate, the
     * first match comes right after the interrupts are enabled, so
     * the threads added in kernel_main() are picked without a one
     * second wait.
     */
    intervalSet(CONFIG::SCHEDINTERVALL, 0);
    _subTick = 0;
    _triggers = 0;
    _id = Dispatcher::assign(PIT::CONFIG::SPI, me());
}

void PIT::trigger()
{
    ++_triggers;
    /*
     * The scheduler preempts every 2 ms, so even a thread that does
     * not yield only holds a slice for that long. The system time
     * keeps its 10 ms steps: delay(), stampToTime(), snooze() and
     * the apps are built on them.
     */
    if (++_subTick >= CONFIG::INTERVALL / CONFIG::SCHEDINTERVALL) {
        _subTick = 0;
        OS::systime++;
    }
    Scheduler::switchover();

    /*
     * The next match follows the schedule of the comparator instead
     * of the moment this handler ran: delivering the interrupt costs
     * a fixed slice (about 70 us under the yield load), and at a 2 ms
     * interval that was enough to slow the system time down by three
     * percent. When the handler runs at or past the scheduled slot -
     * a print locks the interrupts for milliseconds - the schedule is
     * taken up a full interval from now: a match programmed close to
     * "now" could fire before the status bit of this interrupt is
     * cleared and would then be cleared away with it, and the PIT
     * would be silent until the counter wraps.
     *
     * The status bit is therefore cleared before the arm, and
     * comparatorArm() checks afterwards that the match really lies in
     * the future - the host can deschedule this thread between the
     * counter reading and the write, which leaves the arm in the
     * past with the same silent result.
     */
    _nextCompare += _timerInterval;
    const unsigned int now = counter();
    if (static_cast<int>(now - _nextCompare) >= 0) {
        _nextCompare = now + _timerInterval;
    }
    statusClear();
    _nextCompare = comparatorArm(_nextCompare, _timerInterval);
}

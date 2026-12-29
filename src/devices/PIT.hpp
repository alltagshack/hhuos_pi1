#pragma once

#include "Peripherals.hpp"
#include "exceptions/ServiceRoutine.hpp"

/*
 * System timer (ported from the Pi4 project as "PIT").
 * Compare channel 3 is used as the scheduler tick; the counter runs at
 * 1 MHz (1 us steps) on the BCM2835 as well.
 */
class PIT : public ServiceRoutine {
private:
    PIT() = default;
    PIT(const PIT&) = delete;
    void operator=(const PIT&) = delete;

    unsigned int _timerInterval;
    unsigned int _subTick;    ///< interrupts until the system time advances
    unsigned int _nextCompare; ///< scheduled match of the comparator
    unsigned long _triggers;  ///< comparator matches since plugin

    /**
     * Set the compare value and verify with a fresh counter reading
     * that the match lies in the future; a stall between the counter
     * reading and the write would leave it in the past, where the
     * 32 bit match delay wraps and the PIT stays silent.
     * @return the value that is actually armed
     */
    unsigned int comparatorArm(unsigned int value, unsigned int interval);

public:
    enum ADDR {
        BASE = Peripherals::ADDR::PIT,
        STATUS = BASE,
        LOW = BASE + 0x04,
        HIGH = BASE + 0x08,
        Compare0 = BASE + 0x0c,
        Compare1 = BASE + 0x10,
        Compare2 = BASE + 0x14,
        Compare3 = BASE + 0x18 ///< IRQ 35 (= GPU IRQ 3)
    };

    enum CONFIG {
        SPI = 35,              ///< flat IRQ number on the BCM2835 LIC
        MASKBIT = 3,
        INTERVALL = 10000,     ///< 10 ms between system time increments
        SCHEDINTERVALL = 2000, ///< 2 ms between scheduler preemptions
        COMPAREADDR = ADDR::Compare3
    };

    /// Singleton: get the PIT instance.
    static PIT* me()
    {
        static PIT instance;
        return &instance;
    }

    /**
     * Delay.
     * Runs into a loop until systime is reached.
     * @param ms delay in milliseconds
     * @return false if the delay is too short for the PIT interrupt
     */
    bool delay(unsigned int ms);

    /**
     * Getter for the system time interval.
     * The system time keeps its 10 ms granularity no matter how
     * often the scheduler preempts: delay(), stampToTime(),
     * snooze() and the apps count on it.
     * @return microseconds between two system time increments
     */
    int interval();

    /**
     * Setter for the comparator interval (the preemption rate).
     * Attention: the thread run time (ps command) is not converted!
     * @param us new timespan in microseconds between PIT interrupts
     * @param usDelay optional first delay for the comparator
     */
    void intervalSet(unsigned int us, unsigned int usDelay = 1000000);

    /**
     * Stamp to time string.
     * Converts a timestamp (+1 every 10 ms) to "HH:MM:SS".
     * @param ti ticks of the PIT (like OS::systime)
     * @param str array with at least 9 free char fields
     */
    void stampToTime(unsigned long long ti, char* str);

    /// Get the lower 32 bits of the system counter.
    unsigned int counter();

    /// Get the compare value at which an IRQ is fired.
    unsigned int comparator();

    /// Set the compare value at which an IRQ is fired.
    void comparatorSet(unsigned int val);

    /// Comparator matches since plugin() (diagnostics for "ticks").
    unsigned long triggers() const { return _triggers; }

    /// Clear the PIT event bit.
    void statusClear();

    /// Add this service routine to the dispatcher.
    void plugin() override;

    /**
     * Trigger.
     * Counts the systime and triggers the scheduler switch through
     * the threads. Called by the dispatcher.
     */
    void trigger() override;
};

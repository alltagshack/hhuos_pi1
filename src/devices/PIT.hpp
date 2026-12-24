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
        INTERVALL = 10000,     ///< 10 ms between interrupts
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

    /// Getter for the PIT interval.
    int interval();

    /**
     * Setter for the PIT interval.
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

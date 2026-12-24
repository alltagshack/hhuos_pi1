#ifndef __RisingEdge_HPP__
#define __RisingEdge_HPP__ 1

#include "exceptions/Dispatcher.hpp"
#include "exceptions/ServiceRoutine.hpp"
#include "devices/Gpio.hpp"
#include "devices/Peripherals.hpp"

/**
 * it should be reprogrammed, because this shared peripheral
 * interrupt happends for all Rising Edge Pins and not
 * only a single pin. Thus: This ServiceRoutine should have
 * its own dispatching system!
 *
 * Pi1 difference: the Pi4 project uses std::function for the callback;
 * a plain function pointer is used here (no C++ library with
 * -ffreestanding). The interrupt number is the GPIO0 line of the BCM2835
 * legacy interrupt controller (the Pi4 project uses SPI 96 + 49 on the
 * GIC).
 */
class RisingEdge : public ServiceRoutine {

private:
    unsigned int _pin;
    void (*_foo)(int*);
    int* _para;

public:

    enum CONFIG {
        /// GPIO 0 interrupt of the BCM2835 (IRQ 49)
        SPI = 49
    };

    RisingEdge(unsigned int pin, int* para, void (*foo)(int*)) {
        _pin = pin;
        _para = para;
        _foo = foo;
    }

    ~RisingEdge() override {
        plugout();
    }

    /**
     * plugin.
     * this adds the ServiceRoutine to the Dispatcher
     */
    void plugin() override {
        _id = Dispatcher::assign(RisingEdge::CONFIG::SPI, this);
        Gpio::setRising(_pin, true);
    }

    /// remove this routine from Dispatcher map
    void plugout() {
        Gpio::setRising(_pin, false);
        Dispatcher::unassign(_id);
    }

    /**
     * trigger.
     * The Dispatcher tries to trigger this ServiceRoutine.
     */
    void trigger() override {
        if (Gpio::getStatus(_pin) == false) return;
        _foo(_para);
        Gpio::clearStatus(_pin);
    }
};

#endif

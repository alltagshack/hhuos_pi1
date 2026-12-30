#include "devices/Joystick.hpp"

#include "devices/Gpio.hpp"

namespace {

/*
 * The five lines of each control port on the GPIO header, in the
 * order up, down, left, right, fire:
 *
 *   port 1: GPIO 17, 18, 22, 23, 24
 *   port 2: GPIO  5,  6, 12, 13, 16
 *
 * Nothing else is touched: GPIO14/15 carry the serial console,
 * GPIO0/1 the ID EEPROM and GPIO2/3 the I2C pins.
 */
const unsigned int PINS[2][5] = {
    {17, 18, 22, 23, 24},
    { 5,  6, 12, 13, 16},
};

bool configured = false;
bool swap = false;

void config()
{
    if (configured) {
        return;
    }
    for (unsigned int port = 0; port < 2; ++port) {
        for (unsigned int i = 0; i < 5; ++i) {
            Gpio::function(PINS[port][i], Gpio::CONFIG::FUNCTION_IN);
            Gpio::pull(PINS[port][i], Gpio::PULL::UP);
        }
    }
    configured = true;
}

} // namespace

uint8_t Joystick::read(unsigned int port)
{
    if (port < 1 || port > 2) {
        return 0;
    }
    config();
    if (swap) {
        /* The wiring says port 1, the game wants port 2. */
        port = 3 - port;
    }

    uint8_t bits = 0;
    for (unsigned int i = 0; i < 5; ++i) {
        /* Active low: the switch closes the pin to ground. */
        if (!Gpio::getFromRegister(PINS[port - 1][i], Gpio::ADDR::GPLEV0)) {
            bits = static_cast<uint8_t>(bits | (1u << i));
        }
    }

    /*
     * A stick cannot hold up and down (or left and right) at the
     * same time, so that sample is not a stick but a floating input:
     * QEMU reads pins without an emulated pull-up as low, which
     * would otherwise press every direction at once and bury the
     * keyboard matrix in phantom keys. On the real Pi the pull-up
     * makes an open switch read high, this never triggers there.
     */
    if ((bits & 0x03) == 0x03 || (bits & 0x0c) == 0x0c) {
        return 0;
    }
    return bits;
}

bool Joystick::toggleSwap()
{
    swap = !swap;
    return swap;
}

bool Joystick::swapped()
{
    return swap;
}

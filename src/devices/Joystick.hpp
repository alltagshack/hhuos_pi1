#pragma once

#include <stdint.h>

/*
 * The digital control port joysticks on the GPIO header of the Pi1.
 *
 * A digital stick closes five switches to ground: up, down, left,
 * right, fire. The pins are read as inputs with the internal pull-up,
 * so an open switch reads high and a closed one low - nothing
 * connected and a pulled plug are both safe.
 *
 * The pins are configured once on the first read. GPIO14/15 are not
 * among them: the serial console sits there (UART0).
 */
namespace Joystick {

/**
 * Read one control port of the emulated machine.
 * @param port 1 or 2 (the C64 numbering, port 2 is what the games
 *             usually ask for).
 * @return bits 0-4 = up, down, left, right, fire, 1 = pressed.
 */
uint8_t read(unsigned int port);

/**
 * Exchange the two control ports: the GPIO pins that are wired as
 * port 1 are then read as port 2 and the other way round. A short
 * header that only reaches the pins of port 1 gets the stick on the
 * port the games ask for without re-soldering.
 * @return the state after the toggle, true = swapped.
 */
bool toggleSwap();

/// true when the two control ports are exchanged.
bool swapped();

} // namespace Joystick

#pragma once

/*
 * Boot stage indicator on the ACT LED (GPIO16 on a Raspberry Pi 1
 * rev 2 board) for hardware bring-up.
 *
 * QEMU ignores the baud rate, real hardware does not, so a black serial
 * console on the Pi does not say whether the kernel runs at all.  A
 * single long pulse right after the vector table, .bss and the stack
 * are ready answers that question without reading a console:
 *
 *   a ~1.5 s change of the LED  the kernel started
 *   nothing at all              the firmware never started kernel.img
 *
 * The pulse is deliberately long: 250 ms was too short to be noticed
 * reliably by eye.  Later stages (UART up, framebuffer answered) are
 * reported on the serial console instead, which is readable as soon as
 * the clock is right.
 */
#ifdef __cplusplus
extern "C" {
#endif

/// Pulse the ACT LED once for `ms` milliseconds.
void actLedPulse(unsigned ms);

#ifdef __cplusplus
}
#endif

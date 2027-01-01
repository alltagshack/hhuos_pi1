#pragma once

/*
 * Boot stage indicator on the ACT LED (GPIO16 on a Raspberry Pi 1
 * rev 2 board) for hardware bring-up.
 *
 * QEMU ignores the baud rate, real hardware does not, so a black serial
 * console on the Pi does not say whether the kernel runs at all.  The
 * blink count splits the boot into three observable stages:
 *
 *   1  vector table, .bss and the stack are ready (startup.S)
 *   2  the UART is configured and has printed "booting ..." (main.cpp)
 *   3  the framebuffer request answered and the welcome text is drawn
 *
 * Nothing at all means the firmware never started the kernel image; a
 * single blink means the kernel stops before or inside the UART setup;
 * two blinks with a silent console point at the clock/baud rate.
 */
#ifdef __cplusplus
extern "C" {
#endif

/// Pulse the ACT LED `count` times: 250 ms on, 150 ms between pulses.
void actLedPulse(unsigned count);

#ifdef __cplusplus
}
#endif

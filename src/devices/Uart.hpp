#pragma once

#include <stdint.h>

/*
 * PL011 UART on GPIO14/15 (BCM2835).
 */
class Uart {
public:
    static void init(uint32_t baud = 115200);

    static void putc(char c);
    static void puts(const char* text);
    static void putHex(uint32_t value);
    static void putDec(uint32_t value);

    static bool rxReady();
    static char getc();

private:
    static void configureGpio();
    static void requestClock();
};

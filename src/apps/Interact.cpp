#include "OS.hpp"
#include "devices/Serial.hpp"
#include "devices/UsbKeyboard.hpp"
#include "devices/VESA.hpp"
#include "exceptions/Calls.hpp"
#include "libs/Font.hpp"

#include "apps/Shell.hpp"
#include "apps/Interact.hpp"

/// Longest escape sequence that is collected (ESC [ 1 ; 5 C fits).
constexpr int ESC_MAX = 8;

/*
 * A finished escape sequence: the C64 gets it while it has the
 * keyboard, otherwise the console acts on the two it knows - the
 * cursor keys and the page scrolling. Everything else has no console
 * meaning and is dropped.
 */
static void escapeDone(const char* esc, int len)
{
    if (OS::shell->toC64Seq(esc, static_cast<uint8_t>(len))) {
        return;
    }
    if (len < 3 || esc[1] != '[') {
        return;
    }
    if (len == 3) {
        if      (esc[2] == 'A') VESA::me().up();
        else if (esc[2] == 'B') VESA::me().down();
        else if (esc[2] == 'C') VESA::me().right();
        else if (esc[2] == 'D') VESA::me().left();
    } else if (len == 4 && esc[3] == '~') {
        if (esc[2] == '5') {
            VESA::me().offset(-1 * VESA::me().getFont().height(), true);
        } else if (esc[2] == '6') {
            VESA::me().offset(VESA::me().getFont().height(), true);
        }
    }
}

void Interact::main() {

    int ticks = 0;                      // * cursor
    unsigned long now = OS::systime;    // *
    int x, y, fg, bg;                   // *
    Font font;

    UsbKeyboard* usb = UsbKeyboard::me();
    usb->init();

    /*
     * Every input character, no matter if it comes from UART0 or the
     * USB keyboard, goes through the same state machine below.
     */
    auto handleChar = [&](unsigned char ch) {
            if (ch == '\r') {
                ch = '\n'; // makes shell working on raspbootcom input!!!
            }

            VESA::me().getpos(x, y);        // * cursor
            VESA::me().getColor(fg, bg);    // *
            font = VESA::me().getFont();    // *
            x = x * font.width();           // *
            y = y * font.height() +1;       // *
            VESA::me().drawString(font, x, y, bg, CURSOR, 1); // *

            /**
             * Collect an escape sequence until its final byte (0x40 to
             * 0x7e): ESC [ ... like ESC[A or ESC[11~, or ESC O ... for
             * the SS3 form. The finished sequence goes to the C64 while
             * the machine has the keyboard, otherwise the console acts
             * on it. A second ESC cancels, a lone ESC plus a normal
             * character is dropped with it (the Alt+x style of the
             * terminals).
             * look at: https://vt100.net/docs/vt100-ug/chapter3.html
             * and: https://www.xfree86.org/current/ctlseqs.html
             */
            if (_cnt > 0) {
                if (ch == 0x1B) {
                    if (_cnt == 1) {
                        _cnt = -1; // ESC ESC: cancel
                    } else {
                        _esc[0] = static_cast<char>(ch);
                        _cnt = 1;  // restart with this ESC
                    }
                } else if (_cnt == 1) {
                    if (ch == '[' || ch == 'O') {
                        _esc[1] = static_cast<char>(ch);
                        _cnt = 2;
                    } else {
                        _cnt = -1; // not a sequence we know
                    }
                } else {
                    if (_cnt < ESC_MAX) {
                        _esc[_cnt] = static_cast<char>(ch);
                    }
                    _cnt++;
                    const bool final = (ch >= 0x40 && ch <= 0x7E);
                    if (final || _cnt >= ESC_MAX) {
                        escapeDone(_esc, _cnt <= ESC_MAX ? _cnt : ESC_MAX);
                        _cnt = -1;
                    }
                }
            }

            /*
             * Escape sequences are collected before anything else:
             * they belong to the console (cursor, page scrolling) or
             * to the machine (cursor keys, F keys) depending on who
             * has the keyboard, and both need the leading ESC.
             */
            if (_cnt == 0 && ch == 0x1B) {
                _esc[0] = static_cast<char>(ch);
                _cnt = 1;
            } else if (_cnt == 0 && !OS::shell->toC64(ch)) {
                /*
                 * While the emulated C64 has the keyboard the input
                 * goes to its matrix (backspace and return included),
                 * the echo comes with the screen mirror in toC64().
                 */
                if (ch == 0x08 || ch == 0x7F) {
                    // remove input from shell
                    OS::shell->del();
                    OS::serial->write(ch);
                } else if (ch == 0x00 || ch == 0x0C || ch == 0x0F
                        || ch == 0x1E) {
                    /*
                     * Reserved for the C64 keyboard (the sticky
                     * modifiers and RESTORE), never shell input.
                     */
                } else {
                    // add input (the echo comes with the screen mirror)
                    OS::shell->addChar(ch);
                    VESA::me().print(ch);
                }
            }

            // escape sequence done
            if (_cnt==-1) _cnt=0;
    };

    for (;;) {

        if (OS::systime > (now+25)) {       // * cursor
            now = OS::systime;              // *
            ticks = (ticks+1)%50;           // *
        }

        OS::serial->loadOutputFifo();

        /*
         * Drain the fifo in one go: with the frame wait of the
         * machine yielding, this thread is visited again within a
         * few microseconds, but a burst of input must not sit in the
         * 16 byte fifo of the UART meanwhile.
         */
        while (OS::serial->readReady()) {
            handleChar(OS::serial->read());
        }

        /*
         * Poll the USB HID keyboard and feed its characters through
         * the same path as the serial console.
         */
        usb->poll();
        while (usb->readReady()) {
            handleChar(usb->read());
        }

        // * blink cursor improvement -------------------------------
        if (ticks%2 == 0) {
            // hide cursor must be at the same place, color, font where we place it!
            VESA::me().getpos(x, y);
            VESA::me().getColor(fg, bg);
            font = VESA::me().getFont();
            x = x * font.width();
            y = y * font.height() +1;
            VESA::me().drawString(font, x, y, fg, CURSOR, 1);
        }
        if (ticks%2 == 1) {
            VESA::me().getpos(x, y);
            VESA::me().getColor(fg, bg);
            font = VESA::me().getFont();
            x = x * font.width();
            y = y * font.height() +1;
            VESA::me().drawString(font, x, y, bg, CURSOR, 1);
        }

        /*
         * Idle: give the CPU back, like Shell::main does. The
         * scheduler brings this thread around at the next turn, the
         * serial input is polled often enough that way.
         */
        Calls::calling(Calls::ID::YIELD);
    }
}

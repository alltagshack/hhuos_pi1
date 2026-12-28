#include "OS.hpp"
#include "devices/Serial.hpp"
#include "devices/VESA.hpp"
#include "exceptions/Calls.hpp"
#include "libs/Font.hpp"

#include "apps/Shell.hpp"
#include "apps/Interact.hpp"

void Interact::main() {

    int ticks = 0;                      // * cursor
    unsigned long now = OS::systime;    // *
    int x, y, fg, bg;                   // *
    Font font;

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
            unsigned char ch = OS::serial->read();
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
             * fill, clear or interpret escape sequence.
             * look at: https://vt100.net/docs/vt100-ug/chapter3.html
             * and: https://www.xfree86.org/current/ctlseqs.html
             */
            if (_cnt>0) {
                _esc[_cnt] = ch;
                _cnt++;
                if (_cnt==3) {
                    // actually without sending to shell
                    if        (_esc[1] == '[' && _esc[2] == 'A') {
                        VESA::me().up();
                        _cnt=-1; // done
                    } else if (_esc[1] == '[' && _esc[2] == 'B') {
                        VESA::me().down();
                        _cnt=-1; // done
                    } else if (_esc[1] == '[' && _esc[2] == 'C') {
                        VESA::me().right();
                        _cnt=-1; // done
                    } else if (_esc[1] == '[' && _esc[2] == 'D') {
                        VESA::me().left();
                        _cnt=-1; // done
                    }
                }
                if (_cnt>3) {
                    if        (_esc[1] == '[' && _esc[2] == '6' && _esc[3] == '~') {
                        // page down
                        VESA::me().offset(VESA::me().getFont().height(), true);
                    } else if (_esc[1] == '[' && _esc[2] == '5' && _esc[3] == '~') {
                        // page up
                        VESA::me().offset(-1 * VESA::me().getFont().height(), true);
                    }
                    _cnt=-1; // done
                }

            }

            /*
             * While the emulated C64 has the keyboard the input goes
             * to its matrix (backspace and return included), the
             * echo comes with the screen mirror in toC64(). The
             * escape sequences above keep working for the console.
             */
            if (_cnt==0 && !OS::shell->toC64(ch)) {
                if (ch == 0x08 || ch == 0x7F) {
                    // remove input from shell
                    OS::shell->del();
                    OS::serial->write(ch);
                } else if (ch == 0x1B) {
                    // start escape sequence
                    _cnt = 0;
                    _esc[_cnt] = ch;
                    _cnt++;
                } else {
                    // add input (the echo comes with the screen mirror)
                    OS::shell->addChar(ch);
                    VESA::me().print(ch);
                }
            }

            // escape sequence done
            if (_cnt==-1) _cnt=0;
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

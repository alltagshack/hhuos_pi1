#pragma once

#include <stdint.h>

#include "libs/Byte.hpp"
#include "libs/Font.hpp"
#include "libs/Graphics.hpp"
#include "libs/fonts/Font_c64.hpp"

/*
 * VESA driver (ported from the Pi4 project).
 * Singleton wrapper around the linear framebuffer that provides a text
 * console with cursor, colors and a fluent print interface:
 *
 * ~~~~~~~~~~~~~{.cpp}
 * VESA::me()
 *    .print("hello")
 *    .print(value, 16)
 *    .print("\n");
 * ~~~~~~~~~~~~~
 */
class VESA : public Graphics {
public:
    /// Easier mapping of 0-15 to the RGB enumeration.
    static const int _col[16];

    /// Get the VESA instance.
    static VESA& me()
    {
        static VESA instance;
        return instance;
    }

    /// Cursor movement helpers.
    void left();
    void right();
    void up();
    void down();

    /// Cursor left and overwrite with a space.
    void del();

    /// Set the text color (RGB values) and optionally the background color.
    void setColor(int col, int bg = -1);
    void getColor(int& col, int& bg);

    /// Set the text color by RGB bytes.
    void setColor(int r, int g, int b, bool isBackground = false);

    /// Set the default font.
    void setFont(Font& fnt);
    Font& getFont();

    /// Print a 64-bit value.
    VESA& print(unsigned long long z, int base = 16, bool without0x = false);
    /// Print a 32-bit value.
    VESA& print(unsigned long z, int base = 16, bool without0x = false);
    /// Print a number.
    VESA& print(unsigned int z, int base = 10, bool without0x = false);
    /// Print a number. If base = 0 it is printed as double (2 digits).
    VESA& print(long z, int base = 10, bool without0x = false);
    /// Print a signed number.
    VESA& print(int z, int base = 10, bool without0x = false);
    /// Print a double.
    VESA& dblOut(double z, uint8_t digits = 2);
    /// Print "yes" or "no".
    VESA& print(bool bo);
    /// Print a single char.
    VESA& print(char str);
    /// Print a single unsigned char.
    VESA& print(unsigned char str);
    /// Print a char array ('\0' is the end).
    VESA& print(const char* str);

    /**
     * Print a char array starting at the given cursor position.
     * x and y are updated to the new cursor position.
     */
    VESA& print(int& x, int& y, const char* str);

    /// Print a number without touching the cursor.
    VESA& print(int x, int y, int number, int base = 10);
    /// Print a character without touching the cursor.
    VESA& print(int x, int y, char c);

    /**
     * Set the cursor position. Use -1 to leave a value untouched.
     * @param xAlign new line alignment for the next lines
     */
    void setpos(int x, int y, int xAlign = 0);

    /// Get the cursor position.
    void getpos(int& x, int& y);

    /// Number of text rows (like CGA).
    int rows();
    /// Number of characters per row (like CGA).
    int columns();

    /// Set a CGA style attribute for print().
    void setAttribute(byte attr);

    /**
     * Request the framebuffer. The display runs in one mode only:
     * 800x600x32 with a double height virtual screen for the
     * bluescreen (scroll space), the size is fixed here.
     */
    void init();

    /// Modify the y offset of the virtual screen (2x height).
    void offset(int y, bool add = true);

private:
    VESA(const VESA&) = delete;
    VESA& operator=(const VESA&) = delete;

    VESA()
        : _posX(0)
        , _posY(0)
    {
        /* The console uses the C64 character font, nothing else. */
        static Font c64Font;
        c64Font.set(fontC64(), 8, 8);
        setFont(c64Font);
        setColor(RGB::lightgray, RGB::black);
        init();
    }

    Font* _fnt;

    int _textCol;
    int _textColBg;

    /// Cursor position (column).
    int _posX;

    /// Cursor position (row).
    int _posY;
};

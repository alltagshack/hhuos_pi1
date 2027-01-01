#pragma once

#include <stdint.h>

#include "Byte.hpp"
#include "Font.hpp"
#include "Sprite.hpp"

/// Convert 3 bytes to a 24-bit color value.
#define RGB_24(r, g, b) (uint32_t)(((r) << 16) + ((g) << 8) + (b))
/// Convert 4 bytes to ARGB order.
#define RGB_32(a, r, g, b) \
    (uint32_t)(((a) << 24) + ((r) << 16) + ((g) << 8) + (b))

struct Bit32 {
    byte b;
    byte g;
    byte r;
    byte a;
};

struct Bit24 {
    byte r;
    byte g;
    byte b;
};

/*
 * Linear framebuffer graphics driver (ported from the Pi4 project).
 * The VESA class wraps these basic methods into a text console.
 */
class Graphics {
public:
    /// Some nice colors similar to the CGA attribute colors.
    enum RGB : uint32_t {
        black      = 0x000000,
        blue       = 0x0000BB,
        green      = 0x00CC00,
        cyan       = 0x00AAAA,
        red        = 0xCC0000,
        violett    = 0xAA00AA,
        brown      = 0xAA5500,
        lightgray  = 0xCACACA,

        gray       = 0x888888,
        lightblue  = 0xABABFF,
        lightgreen = 0xABFFAB,
        lightcyan  = 0x55FFFF,
        lightred   = 0xFF5555,
        pink       = 0xFF55FF,
        yellow     = 0xFFFF55,
        white      = 0xFFFFFF,

        hhu        = 0x006AB3,
        sun        = 0xFFCC00
    };

    enum CONFIG {
        TABLEN = 8
    };

    int _xres;
    int _yres;
    int _yoffset;

    /**
     * Height of the whole virtual screen: _yres per region, the
     * regions are shell, bluescreen and C64 picture. The firmware
     * may give less than requested, init() stores what was accepted.
     */
    int _yvirt;

    /// Bits per pixel.
    unsigned int _bpp;

    /// Address of the linear framebuffer.
    unsigned char* _lfb;

    Graphics()
    {
        _yoffset = 0;
        _xAlign = 0;
        _xres = 800;
        _yres = 600;
        _yvirt = 600 * 2;
        _bpp = 32;
        _lfb = nullptr;
        _display = true;
    }

    /// Convert a 16-bit 565 color to a 24-bit color.
    static uint32_t lowColorToRGB(uint16_t col565)
    {
        byte red = (col565 & 0xF800) >> 8;
        byte green = (col565 & 0x07E0) >> 3;
        byte blue = (col565 & 0x001F) << 2;
        return RGB_24(red, green, blue);
    }

    /// Read the red, green and blue values of a pixel.
    void readPixel(int x, int y, byte& r, byte& g, byte& b);

    /// Draw a mono bitmap (used by drawString).
    void drawMonoBitmap(int x, int y, unsigned int width, unsigned int height,
        unsigned char* bitmap, int col, int bg = -1);

    /// Draw a string. x and y are pixel coordinates.
    void drawString(Font& fnt, const int& x, const int& y, int col,
        const char* str, int len, int bgColor = -1);
    void drawString(Font& fnt, int& x, int& y, int col, const char* str,
        int len, int bgColor = -1);

    void line(int x, int y, int tox, int toy, int col);
    void rect(int x, int y, int tox, int toy, int col, int fillCol = -1);
    void circle(int x0, int y0, int radius, int col, int fillCol = -1);

    void drawPixel(int x, int y, int col);
    void clear(int fillCol = -1);

    /**
     * Switch the drawing of the kernel itself on or off. While another
     * owner has the display (the C64) the console, the primitives and
     * clear() stay silent; the text is still mirrored to the serial
     * port, so nothing is lost.
     */
    void display(bool on) { _display = on; }

    /// Is the console drawing into the framebuffer right now?
    bool displaying() const { return _display; }

    /// Draw a sprite (16, 24 or 32 bit color image).
    void drawSprite(int x, int y, const Sprite& bmp);

    /// Use alpha as a weighted addition to the difference of color channels.
    void blend(Bit32* from, Bit32* to);

protected:
    int _xAlign;

private:
    /// False while somebody else owns the framebuffer.
    bool _display;

    Graphics(const Graphics& copy) = delete;
    Graphics& operator=(const Graphics&) = delete;
};

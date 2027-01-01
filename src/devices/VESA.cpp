#include "VESA.hpp"

#include "OS.hpp"
#include "kernel/Critical.hpp"
#include "libs/CharTool.hpp"
#include "devices/GpuMbox.hpp"
#include "devices/Peripherals.hpp"
#include "devices/Serial.hpp"

namespace {

/*
 * Diagnostics on the serial port: the framebuffer parameters and the
 * mailbox answers tell us on the real hardware whether the double
 * height screen and the display offset were accepted.
 */
void serialState(const char* text)
{
    if (OS::serial != nullptr) {
        OS::serial->write(text);
    }
}

void serialNum(uint32_t value)
{
    if (OS::serial != nullptr) {
        char buf[16];
        int pos = CharTool::bit64ToStr(value, buf, 10, true);
        buf[pos] = '\0';
        OS::serial->write(buf);
    }
}

} // namespace

const int VESA::_col[16] = {
    RGB::black, RGB::blue, RGB::green, RGB::cyan,
    RGB::red, RGB::violett, RGB::brown, RGB::lightgray,
    /* ... and these are for CGA-like background colors: */
    RGB::gray, RGB::lightblue, RGB::lightgreen, RGB::lightcyan,
    RGB::lightred, RGB::pink, RGB::yellow, RGB::white
};

void VESA::init()
{
    /*
     * The one and only display mode: 800x600, 32 bits per pixel.
     * The C64 picture (640x400 at scale 2) then sits centered with
     * the border color on all four sides, and the triple height
     * virtual screen holds shell, bluescreen and C64 picture as
     * three regions of their own - switching is a y offset flip.
     */
    const int width = 800;
    const int height = 600;
    const int colres = 32;

    _yoffset = 0;

    GpuMbox::_callBuffer[0] = 35 * 4; // length of the message in bytes
    GpuMbox::_callBuffer[1] = GpuMbox::FLAG::REQUEST;

    GpuMbox::_callBuffer[2] = GpuMbox::TAG::SETPHYWH; // tag identifier
    GpuMbox::_callBuffer[3] = 8; // value size in bytes for the request
    GpuMbox::_callBuffer[4] = 8; // value size in bytes for the response
    GpuMbox::_callBuffer[5] = width;
    GpuMbox::_callBuffer[6] = height;

    GpuMbox::_callBuffer[7] = GpuMbox::TAG::SETVIRTWH;
    GpuMbox::_callBuffer[8] = 8;
    GpuMbox::_callBuffer[9] = 8;
    GpuMbox::_callBuffer[10] = width;
    GpuMbox::_callBuffer[11] = height * REGION_COUNT; // one region each

    GpuMbox::_callBuffer[12] = GpuMbox::TAG::SETVIRTOFF;
    GpuMbox::_callBuffer[13] = 8;
    GpuMbox::_callBuffer[14] = 8;
    GpuMbox::_callBuffer[15] = 0; // x offset
    GpuMbox::_callBuffer[16] = 0; // y offset

    GpuMbox::_callBuffer[17] = GpuMbox::TAG::SETDEPTH;
    GpuMbox::_callBuffer[18] = 4;
    GpuMbox::_callBuffer[19] = 4;
    GpuMbox::_callBuffer[20] = colres; // bits per pixel

    GpuMbox::_callBuffer[21] = GpuMbox::TAG::SETPXLORDR;
    GpuMbox::_callBuffer[22] = 4;
    GpuMbox::_callBuffer[23] = 4;
    GpuMbox::_callBuffer[24] = 0; // BGR: byte 0 is blue (RGB_24 order)

    GpuMbox::_callBuffer[25] = GpuMbox::TAG::GETFB;
    GpuMbox::_callBuffer[26] = 8;
    GpuMbox::_callBuffer[27] = 4;
    GpuMbox::_callBuffer[28] = 4096; // alignment parameter
    GpuMbox::_callBuffer[29] = 0; // result frame buffer base address

    GpuMbox::_callBuffer[30] = GpuMbox::TAG::SETALPHA;
    GpuMbox::_callBuffer[31] = 4;
    GpuMbox::_callBuffer[32] = 4;
    GpuMbox::_callBuffer[33] = 0; // A byte FF = transparent

    GpuMbox::_callBuffer[34] = GpuMbox::TAG::LAST;

    /* 28-bit address (MSB) and 4-bit channel value (LSB). */
    const uint32_t reqBuffer =
        (reinterpret_cast<uint32_t>(GpuMbox::_callBuffer) & ~0xFu)
        | (GpuMbox::CHANNEL::PROP & 0xFu);

    /*
     * Bounded waits: without a VideoCore (or in an emulator) the mailbox
     * may never answer and the kernel must not hang forever.
     */
    uint32_t timeout = 1000000;
    while ((Peripherals::read32(GpuMbox::ADDR::STATUS) & GpuMbox::FLAG::FULL)
        && --timeout != 0) {
    }
    if (timeout == 0) {
        serialState("fb: mailbox write timeout\n");
        return;
    }

    Peripherals::write32(GpuMbox::ADDR::WRITE, reqBuffer);

    bool answered = false;
    while (timeout-- != 0) {
        if ((Peripherals::read32(GpuMbox::ADDR::STATUS) & GpuMbox::FLAG::EMPTY)
            != 0) {
            continue;
        }

        /* Is it a reply to our message? */
        if (reqBuffer == Peripherals::read32(GpuMbox::ADDR::READ)) {
            answered = GpuMbox::_callBuffer[1] == GpuMbox::FLAG::RESPONSE;
            break;
        }
    }

    if (answered) {
        GpuMbox::_callBuffer[28] &= 0x3FFFFFFF;
        _xres = GpuMbox::_callBuffer[5];
        _yres = GpuMbox::_callBuffer[6];
        _bpp = GpuMbox::_callBuffer[20];
        _lfb = reinterpret_cast<unsigned char*>(
            static_cast<uint32_t>(GpuMbox::_callBuffer[28]));
        /*
         * The response of the virtual size tells what the firmware
         * really gave: with less than three regions the C64 shares
         * the shell screen (separated() is false then).
         */
        _yvirt = GpuMbox::_callBuffer[11];
        if (_yvirt < _yres) {
            _yvirt = _yres;
        }
    }

    /*
     * Report the framebuffer state on the serial port: the response of
     * the virtual size tells whether the triple height screen (shell,
     * bluescreen, C64) was accepted by the firmware.
     */
    serialState(answered ? "fb: " : "fb: NO RESPONSE, using defaults: ");
    serialNum(_xres);
    serialState("x");
    serialNum(_yres);
    serialState(" depth=");
    serialNum(_bpp);
    serialState(" lfb=");
    serialNum(reinterpret_cast<uint32_t>(_lfb));
    serialState(" virtual=");
    serialNum(GpuMbox::_callBuffer[10]);
    serialState("x");
    serialNum(GpuMbox::_callBuffer[11]);
    serialState(answered ? "\n" : " (defaults are800x600, no framebuffer)\n");
}

void VESA::offset(int y, bool add)
{
    if (add) {
        /* Page scrolling stays inside the shell region. */
        _yoffset += y;
        if (_yoffset < 0) {
            _yoffset = 0;
        }
        if (_yoffset > _yres) {
            /* Scrolling to the end gives a fresh black screen. */
            _yoffset = 0;
            clear();
        }
    } else {
        /* An absolute view: any region the firmware gave us. */
        _yoffset = y;
        if (_yoffset < 0 || _yoffset + _yres > _yvirt) {
            _yoffset = 0;
        }
    }

    applyOffset();
}

void VESA::show(int region)
{
    if (region < 0 || region >= REGION_COUNT
        || region * _yres + _yres > _yvirt) {
        /* Not enough virtual screen: the regions share region 0. */
        region = SHELL_REGION;
    }
    if (region * _yres == _yoffset) {
        return; /* nothing to switch */
    }
    _yoffset = region * _yres;
    applyOffset();
}

unsigned char* VESA::surface(int region)
{
    if (_lfb == nullptr) {
        return nullptr;
    }
    if (region < 0 || region >= REGION_COUNT
        || region * _yres + _yres > _yvirt) {
        region = SHELL_REGION;
    }
    return _lfb + region * _yres * _xres * (_bpp / 8);
}

void VESA::applyOffset()
{
    GpuMbox::_callBuffer[0] = 8 * 4; // length of the message in bytes
    GpuMbox::_callBuffer[1] = GpuMbox::FLAG::REQUEST;
    GpuMbox::_callBuffer[2] = GpuMbox::TAG::SETVIRTOFF;
    GpuMbox::_callBuffer[3] = 8;
    GpuMbox::_callBuffer[4] = 8;
    GpuMbox::_callBuffer[5] = 0; // x offset
    GpuMbox::_callBuffer[6] = _yoffset; // y offset
    GpuMbox::_callBuffer[7] = GpuMbox::TAG::LAST;
    const bool ok = GpuMbox::call(GpuMbox::CHANNEL::PROP);

    serialState("voffset: asked=");
    serialNum(_yoffset);
    serialState(" answered=");
    serialNum(GpuMbox::_callBuffer[6]);
    serialState(ok ? " ok\n" : " FAILED\n");

    if (!ok) {
        /*
         * The display did not switch: draw on the current screen so the
         * bluescreen is at least visible.
         */
        _yoffset = 0;
        clear();
    }
}

void VESA::setColor(int r, int g, int b, bool isBackground)
{
    if (isBackground) {
        _textColBg = RGB_24(r, g, b);
    } else {
        _textCol = RGB_24(r, g, b);
    }
}

void VESA::setColor(int col, int bg)
{
    _textCol = col;

    if (bg >= 0) {
        _textColBg = bg;
    }
}

void VESA::getColor(int& col, int& bg)
{
    col = _textCol;
    bg = _textColBg;
}

void VESA::setFont(Font& fntReference)
{
    _fnt = &fntReference;
}

Font& VESA::getFont()
{
    return *_fnt;
}

VESA& VESA::print(unsigned long z, int base, bool without0x)
{
    return print(static_cast<unsigned long long>(z), base, without0x);
}

VESA& VESA::print(unsigned long long z, int base, bool without0x)
{
    char buffer[26];
    int pos = CharTool::bit64ToStr(z, buffer, base, without0x);
    buffer[pos] = '\0';
    print(buffer);
    return *this;
}

VESA& VESA::print(unsigned int z, int base, bool without0x)
{
    char buffer[26];
    int pos = CharTool::bit64ToStr(z, buffer, base, without0x);
    buffer[pos] = '\0';
    print(buffer);
    return *this;
}

VESA& VESA::print(int z, int base, bool without0x)
{
    return print(static_cast<long>(z), base, without0x);
}

VESA& VESA::print(long z, int base, bool without0x)
{
    char buffer[50];
    int pos;

    if (base == 0) {
        pos = CharTool::doubleToStr(static_cast<double>(z), buffer, 2);
    } else if (base == 16) {
        pos = CharTool::bit64ToStr(z, buffer, base, without0x);
    } else {
        pos = CharTool::intToStr(z, buffer, base);
    }

    buffer[pos] = '\0';
    print(buffer);
    return *this;
}

VESA& VESA::dblOut(double z, uint8_t digits)
{
    char buffer[50];
    int pos = CharTool::doubleToStr(z, buffer, digits);
    buffer[pos] = '\0';
    print(buffer);
    return *this;
}

VESA& VESA::print(bool bo)
{
    if (bo) {
        const char buf[] = { 'y', 'e', 's', '\0' };
        return print(buf);
    }
    const char buf[] = { 'n', 'o', '\0' };
    return print(buf);
}

VESA& VESA::print(char str)
{
    const char buf[] = { str, '\0' };
    return print(buf);
}

VESA& VESA::print(unsigned char str)
{
    return print(static_cast<char>(str));
}

VESA& VESA::print(const char* str)
{
    print(_posX, _posY, str);
    return *this;
}

int VESA::rows()
{
    return _yres / _fnt->height();
}

int VESA::columns()
{
    return _xres / _fnt->width();
}

VESA& VESA::print(int x, int y, int number, int base)
{
    char buffer[26];
    int pos = CharTool::intToStr(number, buffer, base);
    buffer[pos] = '\0';
    print(x, y, buffer);
    return *this;
}

VESA& VESA::print(int& x, int& y, const char* str)
{
    /*
     * The cursor members hold pixel coordinates while the string is drawn.
     * Without this critical section another thread could be scheduled in
     * between and read a half converted cursor value.
     */
    CriticalSection guard;

    /*
     * Every text that appears on the screen is mirrored to the serial
     * port, so the whole system can be observed remotely. The cursor
     * blink uses drawString directly and is not mirrored.
     * Newlines are converted to CRLF by UART0::write().
     */
    if (OS::serial != nullptr) {
        OS::serial->write(str);
    }

    int len = CharTool::len(str);
    x = _fnt->width() * x;
    y = _fnt->height() * y;
    drawString(*_fnt, x, y, _textCol, str, len, _textColBg);
    x = x / _fnt->width();
    y = y / _fnt->height();
    return *this;
}

VESA& VESA::print(int x, int y, char c)
{
    const char buf[] = { c, '\0' };
    return print(x, y, buf);
}

void VESA::setpos(int x, int y, int xAlign)
{
    CriticalSection guard;

    if (xAlign >= 0) {
        _xAlign = _fnt->width() * xAlign;
    }
    if (x >= 0) {
        _posX = x;
    }
    if (y >= 0) {
        _posY = y;
    }
}

void VESA::getpos(int& x, int& y)
{
    CriticalSection guard;

    x = _posX;
    y = _posY;
}

void VESA::setAttribute(byte attr)
{
    byte dummy = attr << 4;
    dummy = dummy >> 4;
    _textCol = _col[dummy];

    dummy = attr >> 4;
    _textColBg = _col[dummy];
}

void VESA::left()
{
    int x;
    int y;
    getpos(x, y);
    x = _fnt->width() * x;
    y = _fnt->height() * y;

    x -= _fnt->width();
    if (x < _xAlign) {
        x = _xres - _fnt->width();
        y -= _fnt->height();
    }
    x = x / _fnt->width();
    y = y / _fnt->height();
    if (y >= 0) {
        setpos(x, y, _xAlign / _fnt->width());
    }
}

void VESA::right()
{
    int x;
    int y;
    getpos(x, y);
    x = _fnt->width() * x;
    y = _fnt->height() * y;

    x += _fnt->width();
    if (x > _xres) {
        x = _xAlign;
        y += _fnt->height();
    }
    if (y > _yres) {
        y -= _fnt->height();
    }
    x = x / _fnt->width();
    y = y / _fnt->height();
    setpos(x, y, _xAlign / _fnt->width());
}

void VESA::up()
{
    int x;
    int y;
    getpos(x, y);
    x = _fnt->width() * x;
    y = _fnt->height() * y;

    y -= _fnt->height();

    x = x / _fnt->width();
    y = y / _fnt->height();
    if (y >= 0) {
        setpos(x, y, _xAlign / _fnt->width());
    }
}

void VESA::down()
{
    int x;
    int y;
    getpos(x, y);
    x = _fnt->width() * x;
    y = _fnt->height() * y;

    y += _fnt->height();
    if (y > _yres) {
        y -= _fnt->height();
    }
    x = x / _fnt->width();
    y = y / _fnt->height();
    setpos(x, y, _xAlign / _fnt->width());
}

void VESA::del()
{
    left();
    int x;
    int y;
    getpos(x, y);
    const char buf[] = { ' ', '\0' };
    print(x, y, buf);
}

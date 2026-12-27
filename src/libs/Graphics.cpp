/*
 * Graphics drawing functions for buffer based graphic modes (ported from
 * the Pi4 project). Used by the VESA text console.
 */

#include "Graphics.hpp"

#include "Byte.hpp"
#include "Font.hpp"
#include "Sprite.hpp"

void Graphics::drawMonoBitmap(int x, int y, unsigned int width,
    unsigned int height, unsigned char* bitmap, int color, int bg)
{
    if (!_display) {
        return;
    }

    /* Width in bytes. */
    const unsigned short widthByte = width / 8 + ((width % 8 != 0) ? 1 : 0);

    for (unsigned int yoff = 0; yoff < height; ++yoff) {
        int xpos = x;
        int ypos = y + static_cast<int>(yoff);

        for (unsigned int xb = 0; xb < widthByte; ++xb) {
            for (int src = 7; src >= 0; --src) {
                if ((1 << src) & *bitmap) {
                    drawPixel(xpos, ypos, color);
                } else if (bg >= 0) {
                    drawPixel(xpos, ypos, bg);
                }
                xpos++;
            }
            bitmap++;
        }
    }
}

void Graphics::drawString(Font& fnt, const int& x, const int& y, int col,
    const char* str, int len, int bgColor)
{
    int dummx = x;
    int dummy = y;
    drawString(fnt, dummx, dummy, col, str, len, bgColor);
}

void Graphics::drawString(Font& fnt, int& x, int& y, int col, const char* str,
    int len, int bgColor)
{
    for (int i = 0; i < len; ++i) {
        /* No scrolling yet: wrap around to the top. */
        if (y >= _yres) {
            y = 0;
        }

        if (*(str + i) == '\n') {
            x = _xAlign;
            y += fnt.height();
        } else if (*(str + i) == '\t') {
            x += (fnt.width() * CONFIG::TABLEN) - x % (fnt.width() * CONFIG::TABLEN);
        } else {
            drawMonoBitmap(x, y, fnt.width(), fnt.height(),
                fnt.getChar(*(str + i)), col, bgColor);
            y += ((x + fnt.width()) / _xres) * fnt.height();
            x = (x + fnt.width()) % _xres;
        }
    }
}

void Graphics::readPixel(int x, int y, byte& r, byte& g, byte& b)
{
    y += _yoffset;

    byte* ptr = reinterpret_cast<byte*>(_lfb + 2 * x + 2 * y * _xres);

    if (x < 0 || x >= _xres || y < 0 || y > _yres * 2) {
        return;
    }

    if (_bpp == 24) {
        ptr = reinterpret_cast<byte*>(_lfb + 3 * x + 3 * y * _xres);
    } else if (_bpp == 32) {
        ptr = reinterpret_cast<byte*>(_lfb + 4 * x + 4 * y * _xres);
        ptr++; /* alpha */
    }

    r = *ptr++;
    g = *ptr++;
    b = *ptr;
}

void Graphics::drawPixel(int x, int y, int col)
{
    if (!_display) {
        return;
    }

    y += _yoffset;

    if (x < 0 || x >= _xres || y < 0 || y >= _yres * 2) {
        return;
    }

    switch (_bpp) {
    case 8:
        *reinterpret_cast<uint32_t*>(_lfb + y * _xres + x) = col;
        return;
    case 15:
    case 16:
        *reinterpret_cast<uint32_t*>(_lfb + (y * 2 * _xres) + (x * 2)) = col;
        return;
    case 24:
        *reinterpret_cast<uint32_t*>(_lfb + (y * 3 * _xres) + (x * 3)) = col;
        return;
    case 32: {
        const int offs = (y * 4 * _xres) + (x * 4);
        Bit32* color1 = reinterpret_cast<Bit32*>(&col);
        Bit32* color2 = reinterpret_cast<Bit32*>(_lfb + offs);
        blend(color1, color2);
        return;
    }
    }
}

void Graphics::blend(Bit32* from, Bit32* to)
{
    if (from->a == 255) {
        /* Incoming color is fully transparent: nothing to do. */
        return;
    }

    if (from->a == 0) {
        /* Result will be fully opaque. */
        to->r = from->r;
        to->g = from->g;
        to->b = from->b;
        to->a = from->a;
        return;
    }

    float alpha = (255 - from->a) / 255.0f;

    float col = to->r - from->r;
    if (col < 0) {
        col *= -1;
    }
    col = alpha * col + to->r;
    if (col > 255) {
        col = 255;
    }
    to->r = static_cast<byte>(col);

    col = to->g - from->g;
    if (col < 0) {
        col *= -1;
    }
    col = alpha * col + to->g;
    if (col > 255) {
        col = 255;
    }
    to->g = static_cast<byte>(col);

    col = to->b - from->b;
    if (col < 0) {
        col *= -1;
    }
    col = alpha * col + to->b;
    if (col > 255) {
        col = 255;
    }
    to->b = static_cast<byte>(col);

    /* The destination alpha is not relevant in this blend. */
}

void Graphics::clear(int fillCol)
{
    if (!_display || _lfb == nullptr) {
        return;
    }

    int offs = _xres * _yoffset * 4;
    uint8_t stepsize = 4;
    const int lfbEnd = _xres * _yres * 4 + offs;

    if (fillCol == -1) {
        fillCol = Graphics::RGB::black;
    }

    switch (_bpp) {
    case 8:
        offs = _xres * _yoffset;
        stepsize = 1;
        break;
    case 15:
    case 16:
        offs = _xres * _yoffset * 2;
        stepsize = 2;
        break;
    case 24:
        offs = _xres * _yoffset * 3;
        stepsize = 3;
        break;
    default:
        break;
    }

    while (offs < lfbEnd) {
        *reinterpret_cast<uint32_t*>(_lfb + offs) = fillCol;
        offs += stepsize;
    }
}

void Graphics::line(int x, int y, int tox, int toy, int col)
{
    const int sx = x < tox ? 1 : -1;
    const int sy = y < toy ? 1 : -1;

    const int dx = sx * (tox - x);
    const int dy = sy * (y - toy);
    int err = dx + dy;
    int e2;

    for (;;) {
        drawPixel(x, y, col);

        if (x == tox && y == toy) {
            break;
        }
        e2 = 2 * err;
        if (e2 > dy) {
            err += dy;
            x += sx;
        }
        if (e2 < dx) {
            err += dx;
            y += sy;
        }
    }
}

void Graphics::rect(int x, int y, int tox, int toy, int col, int fillCol)
{
    int i;
    int j;

    if (fillCol != -1) {
        if (tox < x) {
            i = x;
            x = tox;
            tox = i;
        }
        if (toy < y) {
            i = y;
            y = toy;
            toy = i;
        }

        for (i = x; i <= tox; ++i) {
            for (j = y; j <= toy; ++j) {
                drawPixel(i, j, fillCol);
            }
        }
    }

    line(x, y, tox, y, col);
    line(x, y, x, toy, col);
    line(x, toy, tox, toy, col);
    line(tox, toy, tox, y, col);
}

void Graphics::circle(int x0, int y0, int radius, int col, int fillCol)
{
    int x = radius;
    int y = 0;
    int err = 0;

    while (x >= y) {
        if (fillCol != -1) {
            line(x0 - y, y0 + x, x0 + y, y0 + x, fillCol);
            line(x0 - x, y0 + y, x0 + x, y0 + y, fillCol);
            line(x0 - x, y0 - y, x0 + x, y0 - y, fillCol);
            line(x0 - y, y0 - x, x0 + y, y0 - x, fillCol);

            if (col != fillCol) {
                drawPixel(x0 - y, y0 + x, col);
                drawPixel(x0 + y, y0 + x, col);
                drawPixel(x0 - x, y0 + y, col);
                drawPixel(x0 + x, y0 + y, col);
                drawPixel(x0 - x, y0 - y, col);
                drawPixel(x0 + x, y0 - y, col);
                drawPixel(x0 - y, y0 - x, col);
                drawPixel(x0 + y, y0 - x, col);
            }
        } else {
            drawPixel(x0 - y, y0 + x, col);
            drawPixel(x0 + y, y0 + x, col);
            drawPixel(x0 - x, y0 + y, col);
            drawPixel(x0 + x, y0 + y, col);
            drawPixel(x0 - x, y0 - y, col);
            drawPixel(x0 + x, y0 - y, col);
            drawPixel(x0 - y, y0 - x, col);
            drawPixel(x0 + y, y0 - x, col);
        }

        if (err <= 0) {
            y += 1;
            err += 2 * y + 1;
        }

        if (err > 0) {
            x -= 1;
            err -= 2 * x + 1;
        }
    }
}

void Graphics::drawSprite(int x, int y, const Sprite& bmp)
{
    const unsigned int widthE = bmp.width + x;
    const unsigned int heightE = bmp.height + y;

    if (bmp.bytes_per_pixel == 2) {
        uint16_t* pxl = reinterpret_cast<uint16_t*>(bmp.pixel_data);

        for (unsigned int yy = y; yy < heightE; ++yy) {
            for (unsigned int xx = x; xx < widthE; ++xx) {
                drawPixel(xx, yy, lowColorToRGB(*pxl));
                ++pxl;
            }
        }
    } else if (bmp.bytes_per_pixel == 4) {
        Bit32* pxl = reinterpret_cast<Bit32*>(bmp.pixel_data);

        for (unsigned int yy = y; yy < heightE; ++yy) {
            for (unsigned int xx = x; xx < widthE; ++xx) {
                /* These files are in a slightly different order. */
                pxl->a = 255 - pxl->a;
                drawPixel(xx, yy, RGB_32(pxl->a, pxl->b, pxl->g, pxl->r));
                ++pxl;
            }
        }
    } else {
        Bit24* pxl = reinterpret_cast<Bit24*>(bmp.pixel_data);

        for (unsigned int yy = y; yy < heightE; ++yy) {
            for (unsigned int xx = x; xx < widthE; ++xx) {
                drawPixel(xx, yy, RGB_24(pxl->r, pxl->g, pxl->b));
                ++pxl;
            }
        }
    }
}

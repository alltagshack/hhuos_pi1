/*
 * The few functions the compiler may call instead of inlining them.
 *
 * The kernel is built with -ffreestanding and links without a libc, so
 * a struct copy in Cia::Cia() (or anywhere else) would end in an
 * undefined reference to memcpy without these four.
 *
 * This file is compiled with -fno-builtin (see the Makefile), otherwise
 * GCC could turn the loops below back into calls to themselves.
 */
#include <stddef.h>

extern "C" {

void* memset(void* dest, int value, size_t n)
{
    unsigned char* d = static_cast<unsigned char*>(dest);
    while (n-- > 0) {
        *d++ = static_cast<unsigned char>(value);
    }
    return dest;
}

void* memcpy(void* dest, const void* src, size_t n)
{
    unsigned char* d = static_cast<unsigned char*>(dest);
    const unsigned char* s = static_cast<const unsigned char*>(src);
    while (n-- > 0) {
        *d++ = *s++;
    }
    return dest;
}

void* memmove(void* dest, const void* src, size_t n)
{
    unsigned char* d = static_cast<unsigned char*>(dest);
    const unsigned char* s = static_cast<const unsigned char*>(src);

    if (d < s) {
        while (n-- > 0) {
            *d++ = *s++;
        }
    } else {
        d += n;
        s += n;
        while (n-- > 0) {
            *--d = *--s;
        }
    }
    return dest;
}

int memcmp(const void* a, const void* b, size_t n)
{
    const unsigned char* x = static_cast<const unsigned char*>(a);
    const unsigned char* y = static_cast<const unsigned char*>(b);
    while (n-- > 0) {
        if (*x != *y) {
            return static_cast<int>(*x) - static_cast<int>(*y);
        }
        ++x;
        ++y;
    }
    return 0;
}

} // extern "C"

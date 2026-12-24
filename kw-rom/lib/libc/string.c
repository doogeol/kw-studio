/* kw-rom: the one function of the C library that the ROM has; the compiler may call it too. The ROM links no library: any
 * other missing helper is a link error, which also keeps divisions and 64-bit arithmetic out. */
#include <kw/rom.h>

#ifndef KW_HOST_TEST                    /* the host tests use that of this computer */
void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;

    while (n--)
        *d++ = *s++;
    return dst;
}
#endif

/* kw-bl1: the one function of the C library that BL1 has. BL1 is linked without a library, and the compiler may call memcpy()
 * for the copy of a structure. */
#include <kw/bl1.h>

#ifndef KW_HOST_TEST                    /* the build machine has its own */
void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;

    while (n--)
        *d++ = *s++;
    return dst;
}
#endif

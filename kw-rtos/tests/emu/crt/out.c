/* Platform glue of the differential tests. */
#include "out.h"

#ifdef __arm__

void out_byte(uint8_t c)
{
    *(volatile uint32_t *)0x40000000 = c;       /* console DATA register */
}

/* GCC emits calls to these even for freestanding code (structure copies, array initialisers).
 * NO_IDIOM keeps it from turning their loops into calls of themselves. */
#define NO_IDIOM __attribute__((optimize("no-tree-loop-distribute-patterns")))

NO_IDIOM void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    while (n--)
        *d++ = *s++;
    return dst;
}

NO_IDIOM void *memmove(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    if (d < s)
        while (n--)
            *d++ = *s++;
    else
        while (n--)
            d[n] = s[n];
    return dst;
}

NO_IDIOM void *memset(void *dst, int c, size_t n)
{
    uint8_t *d = dst;
    while (n--)
        *d++ = (uint8_t)c;
    return dst;
}

NO_IDIOM int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *x = a, *y = b;
    for (; n--; x++, y++)
        if (*x != *y)
            return *x - *y;
    return 0;
}

#else

#include <stdio.h>

void out_byte(uint8_t c)
{
    putchar(c);
}

int main(void)
{
    return test_main() & 0xFF;
}

#endif

static volatile uint32_t zero;

NOINLINE uint32_t opaque(uint32_t v)
{
    return v ^ zero;
}

NOINLINE uint64_t opaque64(uint64_t v)
{
    return v ^ zero;
}

void out_str(const char *s)
{
    while (*s)
        out_byte((uint8_t)*s++);
}

void out_hex(uint32_t v)
{
    for (int shift = 28; shift >= 0; shift -= 4)
        out_byte((uint8_t)"0123456789abcdef"[(v >> shift) & 15]);
}

void out_hex64(uint64_t v)
{
    out_hex((uint32_t)(v >> 32));
    out_hex((uint32_t)v);
}

void out_dec(int32_t v)
{
    char digits[12];
    int n = 0;
    uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    do {
        digits[n++] = (char)('0' + u % 10);
        u /= 10;
    } while (u);
    if (v < 0)
        out_byte('-');
    while (n)
        out_byte((uint8_t)digits[--n]);
}

void out_kv(const char *name, uint32_t v)
{
    out_str(name);
    out_byte('=');
    out_hex(v);
    out_byte('\n');
}

void out_kv64(const char *name, uint64_t v)
{
    out_str(name);
    out_byte('=');
    out_hex64(v);
    out_byte('\n');
}

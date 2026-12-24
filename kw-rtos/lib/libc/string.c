/* The string routines of kw-rtos, written for size. memcpy(), memmove() and memset() move words where the addresses
 * allow it, because message queues, file caches and frame buffers go through them; everything else is a byte loop. */
#include <stdint.h>
#include <string.h>
#include <kw/kw_export.h>

KW_EXPORT_HEADER(libc, "string.h");
KW_EXPORT_HEADER(libc, "ctype.h");           /* inline functions, compiled into the module */
KW_EXPORT_HEADER(libc, "inttypes.h");        /* PRIu32 and its like */

/* A word of whatever the memory holds: may_alias, because the callers' objects have types of their own. */
typedef uint32_t __attribute__((may_alias)) word_t;

/* Non-zero if a is no multiple of 4. A shift, because ARMv6-M has no instruction that tests against a constant. */
static inline uint32_t unaligned(uintptr_t a)
{
    return (uint32_t)a << 30;
}

/* A value that waits in one of r8 to r15. An overlapping memmove() needs a fifth register; GCC takes r4 and saves it at
 * the entry, also for the calls that go another way, although r12 is as free as r0 to r3. */
#ifdef __thumb__
#define PUT_ASIDE(place, value)   __asm__("mov %0, %1" : "=h"(place) : "r"(value))
#define TAKE_BACK(value, place)   __asm__("mov %0, %1" : "=r"(value) : "h"(place))
#else
#define PUT_ASIDE(place, value)   ((place) = (value))
#define TAKE_BACK(value, place)   ((value) = (place))
#endif

/* From the last byte to the first: a base and a falling index need no register beyond the four that a function may use
 * freely, so a short copy pays for no push and pop. Right for regions that do not overlap, and for d above s. Regions
 * that lie differently inside their words go byte by byte: ARMv6-M cannot load across a word border.
 * Changes here are measured by tests/emu/test_string.py. */
static inline __attribute__((always_inline)) void copy_down(unsigned char *d, const unsigned char *s, size_t n)
{
    ptrdiff_t i;

    if (n >= 4 && !unaligned((uintptr_t)d ^ (uintptr_t)s)) {
        while (unaligned((uintptr_t)d + n)) {
            n--;
            d[n] = s[n];
        }
        while (n >= 4) {
            n -= 4;
            *(word_t *)(void *)(d + n) = *(const word_t *)(const void *)(s + n);
        }
    }
    for (i = (ptrdiff_t)n; --i >= 0; )
        d[i] = s[i];
}

void *memcpy(void *restrict d, const void *restrict s, size_t n)
{
    copy_down(d, s, n);
    return d;
}
KW_EXPORT(libc, memcpy);

void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *p = d;
    const unsigned char *q = s;
    ptrdiff_t i;
    void *keep;

    if ((uintptr_t)q - (uintptr_t)p >= n) {     /* s is below d, or they do not overlap */
        copy_down(p, q, n);
        return d;
    }
    PUT_ASIDE(keep, d);
    if (n >= 4 && !unaligned((uintptr_t)p | (uintptr_t)q))
        do {
            *(word_t *)(void *)p = *(const word_t *)(const void *)q;
            p += 4;
            q += 4;
            n -= 4;
        } while (n >= 4);
    for (i = (ptrdiff_t)n; --i >= 0; )
        *p++ = *q++;
    TAKE_BACK(d, keep);
    return d;
}
KW_EXPORT(libc, memmove);

void *memset(void *d, int c, size_t n)
{
    unsigned char *p = d;
    ptrdiff_t i;

    if (n >= 4) {
        while (unaligned((uintptr_t)p + n)) {
            n--;
            p[n] = (unsigned char)c;
        }
        c = (unsigned char)c;
        c |= c << 8;
        c |= (int)((uint32_t)c << 16);
        while (n >= 4) {
            n -= 4;
            *(word_t *)(void *)(p + n) = (uint32_t)c;
        }
    }
    for (i = (ptrdiff_t)n; --i >= 0; )
        p[i] = (unsigned char)c;
    return d;
}
KW_EXPORT(libc, memset);

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *p = a, *q = b;

    for (; n; n--, p++, q++)
        if (*p != *q)
            return *p - *q;
    return 0;
}
KW_EXPORT(libc, memcmp);

void *memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = s;

    for (; n; n--, p++)
        if (*p == (unsigned char)c)
            return (void *)(size_t)p;
    return NULL;
}
KW_EXPORT(libc, memchr);

size_t strlen(const char *s)
{
    const char *p = s;

    while (*p)
        p++;
    return (size_t)(p - s);
}
KW_EXPORT(libc, strlen);

size_t strnlen(const char *s, size_t n)
{
    size_t i = 0;

    while (i < n && s[i])
        i++;
    return i;
}
KW_EXPORT(libc, strnlen);

int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        unsigned char x = (unsigned char)*a, y = (unsigned char)*b;

        if (x != y || !x)
            return x - y;
    }
    return 0;
}
KW_EXPORT(libc, strncmp);

int strcmp(const char *a, const char *b)
{
    return strncmp(a, b, (size_t)-1);
}
KW_EXPORT(libc, strcmp);

char *strcpy(char *restrict d, const char *restrict s)
{
    char *p = d;

    while ((*p++ = *s++) != 0) { }
    return d;
}
KW_EXPORT(libc, strcpy);

char *strncpy(char *restrict d, const char *restrict s, size_t n)
{
    char *p = d;

    for (; n && *s; n--)
        *p++ = *s++;
    while (n--)
        *p++ = 0;
    return d;
}
KW_EXPORT(libc, strncpy);

char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c)
            return (char *)(size_t)s;
        if (!*s)
            return NULL;
    }
}
KW_EXPORT(libc, strchr);

char *strrchr(const char *s, int c)
{
    const char *found = NULL;

    do {
        if (*s == (char)c)
            found = s;
    } while (*s++);
    return (char *)(size_t)found;
}
KW_EXPORT(libc, strrchr);

/* Length of the start of s in which strchr(set, character) finds something exactly when want is 1. */
static size_t span(const char *s, const char *set, int want)
{
    const char *p = s;

    for (; *p; p++)
        if ((strchr(set, *p) != NULL) != want)
            break;
    return (size_t)(p - s);
}

size_t strspn(const char *s, const char *set)
{
    return span(s, set, 1);
}

size_t strcspn(const char *s, const char *set)
{
    return span(s, set, 0);
}

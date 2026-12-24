/* strtol(), strtoul(), atoi(), written for size. They keep no state and do not set errno, so that a program may call them
 * without the firmware knowing the thread. */
#include <limits.h>
#include <stdlib.h>
#include <kw/kw_export.h>

#define HALF ((unsigned)sizeof(long) * 4u)      /* bits of half a long */

/* Value of a digit; 36 or more: not a digit in any base. */
static unsigned digit(char c)
{
    unsigned d = (unsigned)(unsigned char)c - '0';

    if (d < 10u)
        return d;
    d = ((unsigned)(unsigned char)c | 32u) - 'a';
    return d < 26u ? d + 10u : 36u;
}

/* The number without its sign. *flags: NEGATIVE, a minus sign; OVER, the value does not fit and the result means nothing. */
enum { NEGATIVE = 1, OVER = 2 };
static unsigned long number(const char *s, char **end, int base, unsigned *flags)
{
    const char *p = s;
    unsigned long v = 0, low, high;
    unsigned d;

    *flags = 0;
    while (*p == ' ' || (unsigned)(unsigned char)*p - '\t' < 5u)
        p++;
    if (*p == '-' || *p == '+')
        *flags = *p++ == '-' ? NEGATIVE : 0u;
    if ((base == 0 || base == 16) && *p == '0' && ((unsigned)p[1] | 32u) == 'x' && digit(p[2]) < 16u) {
        base = 16;
        p += 2;
    } else if (base == 0) {
        base = *p == '0' ? 8 : 10;
    }
    if ((unsigned)base - 2u <= 34u) {
        for (; (d = digit(*p)) < (unsigned)base; p++) {
            s = p + 1;                          /* the end, once there was a digit */
            /* In halves: an overflow shows without a division, which a Cortex-M0 does not have. */
            low = (v & ((1ul << HALF) - 1u)) * (unsigned)base + d;
            high = (v >> HALF) * (unsigned)base + (low >> HALF);
            if (high >> HALF)
                *flags |= OVER;
            v = (high << HALF) | (low & ((1ul << HALF) - 1u));
        }
    }
    if (end)
        *end = (char *)(size_t)s;
    return v;
}

unsigned long strtoul(const char *s, char **end, int base)
{
    unsigned flags;
    unsigned long v = number(s, end, base, &flags);

    if (flags & OVER)
        return ULONG_MAX;
    return flags & NEGATIVE ? 0ul - v : v;
}

long strtol(const char *s, char **end, int base)
{
    unsigned flags;
    unsigned long v = number(s, end, base, &flags);

    if ((flags & OVER) || v > (unsigned long)LONG_MAX)         /* also for LONG_MIN itself: the result is right */
        return flags & NEGATIVE ? LONG_MIN : LONG_MAX;
    return (long)(flags & NEGATIVE ? 0ul - v : v);
}

int atoi(const char *s)
{
    return (int)strtol(s, NULL, 10);
}

#if KW_CFG_POSIX_TIER2                          /* a program reaches them with the POSIX layer only */
KW_EXPORT_HEADER(libc, "stdlib.h");
KW_EXPORT(libc, strtoul);
KW_EXPORT(libc, strtol);
KW_EXPORT(libc, atoi);
#endif

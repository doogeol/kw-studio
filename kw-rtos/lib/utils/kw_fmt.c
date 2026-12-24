/* kw-rtos: text formatting (kw/fmt.h). */
#include <kw/fmt.h>

#if KW_CFG_FMT_LL
typedef uint64_t num_t;
#define NUM_CHARS 21                    /* 20 digits and the sign */
#else
typedef uint32_t num_t;
#define NUM_CHARS 11
#endif

/* n characters: those at s or, with step 0, n times the one at s. A piece at a time, so that neither a call nor a look
 * at the buffer is paid per character. */
static void put(struct kw_fmt_out *o, const char *s, uint32_t n, uint32_t step)
{
    while (n) {
        uint32_t k;
        char *d;

        if (o->len >= o->cap && o->flush)
            (void)o->flush(o);
        if (o->len >= o->cap)
            return;                     /* the caller has counted them */
        k = (uint32_t)(o->cap - o->len);
        if (k > n)
            k = n;
        d = o->buf + o->len;
        o->len = (uint16_t)(o->len + k);
        n -= k;
        do {
            *d++ = *s;
            s += step;
        } while (--k);
    }
}

/* v / 10 without a division: a Cortex-M0 has none, and that of libgcc takes about 100 cycles for 32 bits and 900 for 64.
 * The shifts add up to 8 / 10 of v or a little less, so that the quotient is right or one too small. */
static num_t div10(num_t v)
{
    num_t q = (v >> 1) + (v >> 2);

    q += q >> 4;
    q += q >> 8;
    q += q >> 16;
#if KW_CFG_FMT_LL
    q += q >> 32;
#endif
    q >>= 3;
    return (uint32_t)v - (uint32_t)q * 10u > 9u ? q + 1u : q;
}

int kw_vfmt(struct kw_fmt_out *o, const char *fmt, va_list ap)
{
    uint32_t total = 0;

    for (;;) {
        char tmp[NUM_CHARS], c;
        const char *s = fmt, *percent;
        uint32_t width = 0, precision = UINT32_MAX;
        uint32_t len, fill, dot = 0, left = 0, zero = 0, longs = 0;

        while (*fmt && *fmt != '%')
            fmt++;
        len = (uint32_t)(fmt - s);
        if (len)
            put(o, s, len, 1);
        total += len;
        if (!*fmt)
            break;

        percent = fmt++;
        for (;; fmt++) {
            if (*fmt == '-')
                left = 1;
            else if (*fmt == '0')
                zero = 1;
            else
                break;
        }
        for (;;) {
            uint32_t n = 0;

            if (*fmt == '*') {
                n = (uint32_t)va_arg(ap, int);
                fmt++;
            } else {
                for (; *fmt >= '0' && *fmt <= '9'; fmt++)
                    n = n * 10u + (uint32_t)(*fmt - '0');
            }
            if (dot) {
                precision = n;          /* a negative one is huge here: none */
                break;
            }
            width = n;
            if (*fmt != '.')
                break;
            dot = 1;
            fmt++;
        }
        if ((int32_t)width < 0) {
            left = 1;
            width = 0u - width;
        }
        for (; *fmt == 'l' || *fmt == 'z' || *fmt == 'h'; fmt++)
            longs += *fmt == 'l';

        c = *fmt++;
        if (longs > 1 && !KW_CFG_FMT_LL)
            c = 0;                      /* its argument is wider than what would be read: not known */
        len = 1;
        s = tmp;
        switch (c) {
        case 's':
            s = va_arg(ap, const char *);
            if (!s)
                s = "(null)";
            for (len = 0; len < precision && s[len]; len++) { }
            zero = 0;
            break;
        case 'c':
            c = (char)va_arg(ap, int);
            /* fall through */
        case '%':
            tmp[0] = c;
            zero = 0;
            break;
        case 'd':
        case 'i':
        case 'u':
        case 'x':
        case 'X':
        case 'p': {
            char *p = tmp + sizeof(tmp);
            uint32_t base = 16, negative = 0;
            num_t v;

            if (c == 'p') {
                v = (uint32_t)(uintptr_t)va_arg(ap, void *);
                width = 8;
                zero = 1;
                left = 0;
            } else {
#if KW_CFG_FMT_LL
                if (longs > 1)
                    v = va_arg(ap, unsigned long long);
                else
#endif
                    v = va_arg(ap, unsigned);
                if (c == 'd' || c == 'i') {
                    base = 10;
#if KW_CFG_FMT_LL
                    if (longs <= 1)
                        v = (num_t)(int64_t)(int32_t)v;
#endif
                    negative = (uint32_t)(v >> (sizeof(v) * 8u - 1u));
                    if (negative)
                        v = 0u - v;
                } else if (c == 'u') {
                    base = 10;
                }
            }
            do {
                num_t q = base == 16 ? v >> 4 : div10(v);
                uint32_t digit = (uint32_t)v - (uint32_t)q * base;

                *--p = (char)(digit + (digit < 10 ? '0' : ('A' - 10) + (c & 0x20)));   /* the case of c */
                v = q;
            } while (v);
            if (left)
                zero = 0;
            if (negative) {
                if (zero) {             /* the sign goes in front of the zeros */
                    put(o, "-", 1, 1);
                    total++;
                    if (width)
                        width--;
                } else {
                    *--p = '-';
                }
            }
            s = p;
            len = (uint32_t)(tmp + sizeof(tmp) - p);
            break;
        }
        default:                        /* what its arguments are is unknown: copy, do not misread */
            s = percent;
            for (len = 0; s[len]; len++) { }
            fmt = s + len;
            width = 0;
            break;
        }

        fill = width > len ? width - len : 0;
        total += fill + len;
        if (fill && !left)
            put(o, zero ? "0" : " ", fill, 0);
        put(o, s, len, 1);
        if (fill && left)
            put(o, " ", fill, 0);
    }
    if (o->flush)
        (void)o->flush(o);
    return (int)total;
}

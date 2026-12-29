/* kw-rtos: formatted text without a device (kw/fmt.h). The device part is kw_print.c.
 * kw-rtos에서 장치 없이 텍스트를 서식화한다(kw/fmt.h). 장치 처리는 kw_print.c에 있다. */
#include <kw/fmt.h>
#include <kw/kw_err.h>
#include <kw/kw_export.h>

#if KW_CFG_FMT_LL
typedef uint64_t num_t;
#define NUM_CHARS 21                    /* 20 digits and the sign / 숫자 20자리와 부호 */
#else
typedef uint32_t num_t;
#define NUM_CHARS 11
#endif

/* n characters: those at s or, with step 0, n times the one at s. A piece at a time, so that neither a call nor a look
 * at the buffer is paid per character.
 * s의 문자 n개 또는 step이 0이면 s의 문자 하나를 n번 쓴다. 문자마다 호출하거나 버퍼를 살피는 비용을 피하려고 조각 단위로
 * 처리한다. */
static void put(struct kw_fmt_out *o, const char *s, uint32_t n, uint32_t step)
{
    while (n) {
        uint32_t k;
        char *d;

        if (o->len >= o->cap && o->flush)
            (void)o->flush(o);
        if (o->len >= o->cap)
            return;                     /* the caller has counted them / 호출자가 이미 개수를 셌다. */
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
 * The shifts add up to 8 / 10 of v or a little less, so that the quotient is right or one too small.
 * 나눗셈 없이 v / 10을 구한다. Cortex-M0에는 나눗셈 명령이 없으며 libgcc로는 32비트에 약 100사이클, 64비트에 약 900사이클이
 * 든다. 시프트한 값의 합은 v의 8 / 10이거나 조금 작아 몫이 맞거나 1 작다. */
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
                precision = n;          /* a negative one is huge here: none
                                         * 음수는 여기서 아주 큰 값이 되므로 없는 것으로 본다. */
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
            c = 0;                      /* its argument is wider than what would be read: not known
                                         * 인자가 읽을 값보다 넓어 알 수 없는 형식으로 본다. */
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

                *--p = (char)(digit + (digit < 10 ? '0' : ('A' - 10) + (c & 0x20)));   /* the case of c / c의 경우 */
                v = q;
            } while (v);
            if (left)
                zero = 0;
            if (negative) {
                if (zero) {             /* the sign goes in front of the zeros / 부호는 0들 앞에 놓는다. */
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
        default:                        /* what its arguments are is unknown: copy, do not misread
                                         * 인자 형식을 모르므로 잘못 읽지 않도록 그대로 복사한다. */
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

int kw_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    struct kw_fmt_out o;
    int n;

    o.buf = buf;
    o.len = 0;
    o.cap = (uint16_t)(size == 0 ? 0u : size - 1u > 65535u ? 65535u : size - 1u);
    o.flush = NULL;
    o.ctx = NULL;
    n = kw_vfmt(&o, fmt, ap);
    if (size != 0)
        buf[o.len] = '\0';
    return n;
}

int kw_snprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = kw_vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}

#define PRINT_BUF 32u                   /* kw_print_fn promises it / kw_print_fn이 보장한다. */

struct print_out {
    struct kw_fmt_out o;
    kw_print_fn put;
    int result;                         /* last result, stopping on error / 오류가 나면 멈추고 마지막 결과를 유지한다. */
    char buf[PRINT_BUF];
};

_Static_assert(offsetof(struct print_out, o) == 0, "print_flush needs the initial member");

static int print_flush(struct kw_fmt_out *o)
{
    /* print_flush only receives the initial member of print_out.
     * print_flush에는 print_out의 첫 멤버만 넘어온다. */
    struct print_out *p = (struct print_out *)o;

    if (o->len != 0 && p->result >= 0)
        p->result = p->put(o->ctx, o->buf, o->len);
    o->len = 0;
    return 0;
}

int kw_vprint(kw_print_fn put_text, void *ctx, const char *fmt, va_list ap)
{
    struct print_out p;                 /* set field by field: buf needs no value / 필드별로 설정한다. buf에는 값이 필요 없다. */
    int n;

    if (put_text == NULL)
        return KW_EINVAL;
    p.o.buf = p.buf;
    p.o.len = 0;
    p.o.cap = PRINT_BUF;
    p.o.flush = print_flush;
    p.o.ctx = ctx;
    p.put = put_text;
    p.result = 0;
    n = kw_vfmt(&p.o, fmt, ap);
    return p.result < 0 ? p.result : n;
}

/* ---- exports for loadable modules ------------------------------------------------------------------
 * 동적 모듈용 내보내기 항목 */
KW_EXPORT_HEADER(text, "kw/fmt.h");
KW_EXPORT_ATTR(text, kw_vfmt, kw_vfmt, "nodecl");               /* a va_list has no declaration that a key can cover
                                                                 * va_list에는 키에 반영할 수 있는 선언이 없다. */
KW_EXPORT_ATTR(text, kw_vsnprintf, kw_vsnprintf, "nodecl");
KW_EXPORT(text, kw_snprintf);
KW_EXPORT_ATTR(text, kw_vprint, kw_vprint, "nodecl");

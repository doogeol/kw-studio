/* A tiny printf-like formatter (%d %u %x %X %c %s %%, flags '-' and '0', width, precision, ll) and its use.
 * 작은 printf 스타일 포매터와 사용 예다. %d %u %x %X %c %s %%, 플래그 '-'와 '0', 폭, 정밀도, ll을 지원한다. */
#include <stdarg.h>
#include "out.h"

static int emitted;

static void emit(char c)
{
    out_byte((uint8_t)c);
    emitted++;
}

static void pad(int n, char c)
{
    while (n-- > 0)
        emit(c);
}

static void number(uint64_t value, int negative, unsigned base, int upper, int width, int zero, int left)
{
    char digits[24];
    int n = 0;
    do {
        unsigned d = (unsigned)(value % base);
        digits[n++] = (char)(d < 10 ? '0' + d : (upper ? 'A' : 'a') + d - 10);
        value /= base;
    } while (value);
    int length = n + negative;
    if (!left && !zero)
        pad(width - length, ' ');
    if (negative)
        emit('-');
    if (!left && zero)
        pad(width - length, '0');
    while (n)
        emit(digits[--n]);
    if (left)
        pad(width - length, ' ');
}

static int vfmt(const char *f, va_list ap)
{
    emitted = 0;
    for (; *f; f++) {
        if (*f != '%') {
            emit(*f);
            continue;
        }
        int left = 0, zero = 0, width = 0, precision = -1, wide = 0;
        for (f++; *f == '-' || *f == '0'; f++)
            if (*f == '-')
                left = 1;
            else
                zero = 1;
        if (*f == '*') {
            width = va_arg(ap, int);
            f++;
        } else {
            for (; *f >= '0' && *f <= '9'; f++)
                width = width * 10 + (*f - '0');
        }
        if (*f == '.')
            for (precision = 0, f++; *f >= '0' && *f <= '9'; f++)
                precision = precision * 10 + (*f - '0');
        for (; *f == 'l'; f++)
            wide++;
        switch (*f) {
        case 'd':
        case 'i': {
            int64_t v = wide >= 2 ? va_arg(ap, long long) : va_arg(ap, int);
            number(v < 0 ? 0 - (uint64_t)v : (uint64_t)v, v < 0, 10, 0, width, zero, left);
            break;
        }
        case 'u':
        case 'x':
        case 'X': {
            uint64_t v = wide >= 2 ? va_arg(ap, unsigned long long) : va_arg(ap, unsigned);
            number(v, 0, *f == 'u' ? 10 : 16, *f == 'X', width, zero, left);
            break;
        }
        case 'c':
            if (!left)
                pad(width - 1, ' ');
            emit((char)va_arg(ap, int));
            if (left)
                pad(width - 1, ' ');
            break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            int length = 0;
            while (s[length] && (precision < 0 || length < precision))
                length++;
            if (!left)
                pad(width - length, ' ');
            for (int i = 0; i < length; i++)
                emit(s[i]);
            if (left)
                pad(width - length, ' ');
            break;
        }
        case '%':
            emit('%');
            break;
        default:
            emit('?');
        }
    }
    return emitted;
}

static NOINLINE int fmt(const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    int n = vfmt(f, ap);
    va_end(ap);
    return n;
}

int test_main(void)
{
    int total = 0;
    int32_t min = (int32_t)opaque(0x80000000);
    total += fmt("plain text, 100%%\n");
    total += fmt("[%d] [%d] [%d] [%i]\n", 0, -1, 2147483647, min);
    total += fmt("[%u] [%u] [%x] [%X] [%x]\n", 0u, 4294967295u, 0xdeadbeefu, 0xdeadbeefu, opaque(0));
    total += fmt("[%5d] [%-5d] [%05d] [%5d] [%05d]\n", 42, 42, 42, -42, -42);
    total += fmt("[%8x] [%-8x] [%08X] [%2x]\n", 0xabcu, 0xabcu, 0xabcu, 0x12345u);
    total += fmt("[%c] [%3c] [%-3c] [%s] [%10s] [%-10s] [%.3s] [%8.2s]\n", 'a', 'b', 'c', "str", "right", "left",
                 "truncated", "xyz");
    total += fmt("[%lld] [%lld] [%llu] [%llx]\n", -9223372036854775807LL - 1, 9223372036854775807LL,
                 18446744073709551615ULL, 0x123456789abcdef0ULL);
    total += fmt("[%*d] [%*d] [%d %s %llx %c %u]\n", 6, 123, 2, 12345, -7, "mixed", 0xfedcba9876543210ULL, '!',
                 opaque(77));
    total += fmt("%d %d %d %d %d %d %d %d %d %d %d %d\n", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12);
    total += fmt("%lld %d %lld %d %lld\n", 1LL << 40, 2, -(1LL << 41), 4, 5LL);
    total += fmt("[%q] [%]\n", 1);
    for (uint32_t v = 1, i = 0; i < 11; i++, v *= 10)
        total += fmt("%11u|%-11d|%011d|%x\n", v - 1, (int)(0 - v), (int)v, v);
    out_kv("total", (uint32_t)total);
    return 0;
}

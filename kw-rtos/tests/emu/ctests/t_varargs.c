/* Variable argument lists: ints, 64-bit values (8-byte aligned in the AAPCS), strings, promoted small
 * types, more arguments than registers, va_copy and a va_list passed on to another function.
 * 가변 인수 목록을 검사한다. int, 64비트 값(AAPCS에서 8바이트 정렬), 문자열, 작은 타입의 승격, 레지스터보다 많은 인수,
 * va_copy, 다른 함수에 전달한 va_list를 다룬다. */
#include <stdarg.h>
#include "out.h"

static NOINLINE int32_t sum_ints(int n, ...)
{
    va_list ap;
    int32_t sum = 0;
    va_start(ap, n);
    while (n--)
        sum += va_arg(ap, int);
    va_end(ap);
    return sum;
}

static NOINLINE uint64_t sum_wide(int n, ...)
{
    va_list ap;
    uint64_t sum = 0;
    va_start(ap, n);
    for (int i = 0; i < n; i++)
        sum += va_arg(ap, uint64_t) * (uint64_t)(i + 1);
    va_end(ap);
    return sum;
}

/* kinds: i int, u unsigned, q int64, s string (its length and first character), c char
 * 종류는 i가 int, u가 unsigned, q가 int64, s가 문자열(길이와 첫 문자), c가 char다. */
static uint32_t vmixed(const char *kinds, va_list ap)
{
    uint32_t h = 0x1505;
    for (; *kinds; kinds++) {
        switch (*kinds) {
        case 'i': h = mix(h, (uint32_t)va_arg(ap, int)); break;
        case 'u': h = mix(h, va_arg(ap, unsigned)); break;
        case 'q': h = mix64(h, (uint64_t)va_arg(ap, int64_t)); break;
        case 'c': h = mix(h, (uint32_t)(va_arg(ap, int) & 0xFF)); break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            uint32_t n = 0;
            while (s[n])
                n++;
            h = mix(h, n << 8 | (uint8_t)s[0]);
            break;
        }
        }
    }
    return h;
}

static NOINLINE uint32_t mixed(const char *kinds, ...)
{
    va_list ap;
    va_start(ap, kinds);
    uint32_t h = vmixed(kinds, ap);
    va_end(ap);
    return h;
}

static NOINLINE uint32_t twice(const char *kinds, ...)      /* walks the list two times / 목록을 두 번 순회한다. */
{
    va_list ap, again;
    va_start(ap, kinds);
    va_copy(again, ap);
    uint32_t first = vmixed(kinds, ap);
    uint32_t second = vmixed(kinds, again);
    va_end(again);
    va_end(ap);
    return first == second ? first : 0xBAD;
}

static NOINLINE uint32_t after_fixed(uint32_t a, uint64_t b, int c, ...)    /* the variadic part starts on the stack
     * 가변 인수 부분은 스택에서 시작한다. */
{
    va_list ap;
    va_start(ap, c);
    uint32_t h = mix64(mix(mix(1, a), (uint32_t)c), b);
    h = mix(h, (uint32_t)va_arg(ap, int));
    h = mix64(h, va_arg(ap, uint64_t));
    h = mix(h, (uint32_t)va_arg(ap, int));
    va_end(ap);
    return h;
}

int test_main(void)
{
    int8_t tiny = (int8_t)opaque(0xF0);
    uint16_t half = (uint16_t)opaque(0xFFEE);
    out_kv("sum0", (uint32_t)sum_ints(0));
    out_kv("sum1", (uint32_t)sum_ints(1, -5));
    out_kv("sum3", (uint32_t)sum_ints(3, 1, 2, 3));
    out_kv("sum4", (uint32_t)sum_ints(4, 1, -2, 3, -4));
    out_kv("sum12", (uint32_t)sum_ints(12, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, (int)opaque(12)));
    out_kv("promoted", (uint32_t)sum_ints(3, tiny, half, 'A'));
    out_kv64("wide1", sum_wide(1, 0x100000002ULL));
    out_kv64("wide4", sum_wide(4, opaque64(0x1111111111111111), 2ULL, 0xFFFFFFFFFFFFFFFFULL, 1ULL << 63));
    out_kv("mixed1", mixed("iqi", 1, (int64_t)-2, 3));
    out_kv("mixed2", mixed("qiq", (int64_t)opaque64(0x123456789A), 7, (int64_t)1 << 40));
    out_kv("mixed3", mixed("iiqsicu", 1, 2, (int64_t)3, "four", 5, 'c', 4000000000u));
    out_kv("mixed4", mixed("sqsqs", "a", (int64_t)-1, "bcd", (int64_t)0x7FFFFFFFFFFFFFFF, ""));
    out_kv("mixed5", mixed("iiiiiiiiqiq", 1, 2, 3, 4, 5, 6, 7, 8, (int64_t)9, 10, (int64_t)11));
    out_kv("twice", twice("iqsui", -1, (int64_t)opaque64(0xAABBCCDDEEFF), "copy", 99u, 100));
    out_kv("after_fixed", after_fixed(opaque(1), 0x200000003ULL, 4, 5, 0x600000007ULL, 8));
    return 0;
}

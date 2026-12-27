/* The number conversions and the string functions of lib/libc against those of the host, and the heap of a program
 * (kw/heap_impl.h). The same code runs as Cortex-M0 code, where a long has 32 bits, in tests/emu/test_libc_m0.py.
 * lib/libc의 숫자 변환과 문자열 함수를 호스트의 함수와 비교하고 프로그램의 힙(kw/heap_impl.h)을 검사한다.
 * tests/emu/test_libc_m0.py에서는 같은 코드를 long이 32비트인 Cortex-M0용으로 실행한다. */
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "kw_test.h"
#include "libc_under_test.h"

static uint32_t rnd(uint32_t *r)
{
    *r ^= *r << 13;
    *r ^= *r >> 17;
    *r ^= *r << 5;
    return *r;
}

static const int bases[] = { 0, 2, 8, 10, 16, 36 };

/* 1 if both conversions of s are those of the host, errno apart.
 * errno를 제외하고 s의 두 변환 모두 호스트와 같으면 1이다. */
static int same(const char *s, int base)
{
    char *end = NULL, *want_end = NULL;
    long v, want = strtol(s, &want_end, base);
    unsigned long u, want_u;
    int ok;

    errno = 77;
    v = kwl_strtol(s, &end, base);
    ok = v == want && end == want_end && errno == 77 && kwl_strtol(s, NULL, base) == want;
    want_u = strtoul(s, &want_end, base);
    errno = 77;
    end = NULL;
    u = kwl_strtoul(s, &end, base);
    ok = ok && u == want_u && end == want_end && errno == 77;
    if (!ok)
        printf("  \"%s\" base %d: %ld and %lu, the host has %ld and %lu\n", s, base, v, u, want, want_u);
    return ok;
}

static void test_libc_strtol(void)
{
    static const char *const texts[] = {
        "0", "1", "-1", "+7", "42", "077", "08", "0x1F", "0X1f", "-0x10", "0x", "0xg", "x1", "z", "Zz", "", " ", "-", "+", "- 1",
        "+-1", " \t\n\v\f\r12", "\b1", "12 3", "12abc", "1@", "1[", "1`", "1{", "1/", "1:", "\3771", "1\377", "00000000000000000000000000001",
        "7fffffffffffffff", "8000000000000000", "ffffffffffffffff", "10000000000000000", "-8000000000000001",
        "9223372036854775807", "9223372036854775808", "-9223372036854775808", "-9223372036854775809",
        "18446744073709551615", "18446744073709551616", "-18446744073709551615", "-18446744073709551616",
        "99999999999999999999999999999999999999999", "-99999999999999999999999999999999999999999", "2147483647", "-2147483649",
        "4294967295", "4294967296", "111111111111111111111111111111111111111111111111111111111111111111111111111111111",
    };
    char s[32], *end;
    uint32_t i, k, n, r = 1, bad = 0;

    for (i = 0; i < sizeof(texts) / sizeof(texts[0]); i++)
        for (k = 0; k < sizeof(bases) / sizeof(bases[0]); k++)
            CHECK(same(texts[i], bases[k]));
    /* random texts of characters that matter
     * 관련 문자로 만든 무작위 텍스트 */
    for (i = 0; i < 20000; i++) {
        n = rnd(&r) % (sizeof(s) - 1);
        for (k = 0; k < n; k++)
            s[k] = "0123456789abcdefxXyzZ+- 0019ffFF"[rnd(&r) % (k < 3 ? 32 : 16)];
        s[n] = 0;
        if (!same(s, bases[i % 6]) && ++bad == 3)
            break;
    }
    CHECK(bad == 0);
    /* a base that does not exist: no number
     * 유효하지 않은 진법이라 숫자가 없다. */
    for (i = 0; i < 5; i++) {
        static const int wrong[] = { 1, 37, -1, -10, INT_MIN };
        end = NULL;
        CHECK(kwl_strtol("11", &end, wrong[i]) == 0 && end != NULL && *end == '1' && end[1] == '1');
        CHECK(kwl_strtoul("00", NULL, wrong[i]) == 0);
    }
    CHECK(kwl_strtol("99999999999999999999", NULL, 10) == LONG_MAX);
    CHECK(kwl_strtol("-99999999999999999999", NULL, 10) == LONG_MIN);
    CHECK(kwl_strtoul("99999999999999999999", NULL, 10) == ULONG_MAX);
}

static void test_libc_atoi(void)
{
    CHECK(kwl_atoi("0") == 0 && kwl_atoi("  -12x") == -12 && kwl_atoi("+2147483647") == INT_MAX);
    CHECK(kwl_atoi("-2147483648") == INT_MIN && kwl_atoi("0x10") == 0 && kwl_atoi("010") == 10 && kwl_atoi("") == 0);
}

static void test_libc_strings(void)
{
    static const char text[] = "abcabc\xE1z";
    char d[12], want[12];
    uint32_t i;
    int c;

    for (c = -300; c < 600; c++) {
        CHECK(kwl_strrchr(text, c) == strrchr(text, c));
        CHECK(kwl_strchr(text, c) == strchr(text, c));
        CHECK(kwl_memchr(text, c, 5) == memchr(text, c, 5));
    }
    CHECK(kwl_strrchr("", 0) != NULL && kwl_strrchr("", 'a') == NULL);
    for (i = 0; i < 12; i++) {
        CHECK(kwl_strnlen(text, i) == (i < 8 ? i : 8));
        memset(d, 'x', sizeof(d));
        memset(want, 'x', sizeof(want));
        CHECK(kwl_strncpy(d, text, i) == d);
        strncpy(want, text, i);
        CHECK(memcmp(d, want, sizeof(d)) == 0);
    }
    CHECK(kwl_strnlen(text, (size_t)-1) == 8 && kwl_strnlen(NULL, 0) == 0);
    d[9] = 'y';
    CHECK(kwl_strcpy(d, text) == d && memcmp(d, text, sizeof(text)) == 0 && d[9] == 'y');
}

/* Bytes of the block at p, as many as were asked for, rounded up.
 * p에 있는 블록의 바이트 수는 요청량을 올림한 값이다. */
#define HEAD 4u
#define LARGEST (KWL_HEAP_BYTES - 8u - HEAD)

static void test_heap_blocks(void)
{
    char *a, *b, *c, *p;
    uint32_t i;

    CHECK(kwl_malloc(LARGEST + 1) == NULL);
    p = kwl_malloc(LARGEST);                    /* the whole heap / 힙 전체 */
    CHECK(p == kwl_heap + 8);
    CHECK(kwl_malloc(0) == NULL);
    kwl_free(p);
    a = kwl_malloc(1);
    b = kwl_malloc(4);
    c = kwl_malloc(5);
    CHECK(a == p && b == a + 8 && c == b + 8);  /* 1..4 bytes take 8, 5..12 take 16
                                                 * 1~4바이트는 8바이트를, 5~12바이트는 16바이트를 차지한다. */
    p = kwl_malloc(0);
    CHECK(p == c + 16);
    CHECK(((uintptr_t)a & 7u) == 0);
    kwl_free(NULL);
    kwl_free(b);
    CHECK(kwl_malloc(3) == b);                  /* first fit / 처음 맞는 블록을 선택한다. */
    kwl_free(a);
    kwl_free(c);
    kwl_free(b);
    CHECK(kwl_malloc(28) == a);                 /* three neighbours, given back in any order, are one block again
                                                 * 인접한 세 블록은 어떤 순서로 반납하든 다시 한 블록이 된다. */
    kwl_free(a);
    kwl_free(p);
    p = kwl_malloc(LARGEST);
    CHECK(p == a);
    for (i = 0; p && i < LARGEST; i++)
        p[i] = (char)0xFF;
    kwl_free(p);
    CHECK(kwl_malloc((size_t)-1) == NULL && kwl_malloc((size_t)-4) == NULL && kwl_malloc((size_t)-12) == NULL);
    CHECK(kwl_malloc(KWL_HEAP_BYTES) == NULL);
    CHECK(kwl_locked == 0 && kwl_lock_calls > 0);
}

static void test_heap_calloc_realloc(void)
{
    char *p, *q;
    uint32_t i, sum = 0;

    CHECK(kwl_calloc((size_t)-1, 2) == NULL);
    CHECK(kwl_calloc((size_t)1 << (sizeof(size_t) * 4), (size_t)1 << (sizeof(size_t) * 4)) == NULL);
    CHECK(kwl_calloc(KWL_HEAP_BYTES, KWL_HEAP_BYTES) == NULL);
    p = kwl_calloc(10, 10);                     /* memory that test_heap_blocks() filled with 0xFF
                                                 * test_heap_blocks()가 0xFF로 채운 메모리 */
    CHECK(p != NULL);
    for (i = 0; p && i < 100; i++)
        sum += (unsigned char)p[i];
    CHECK(sum == 0);
    kwl_free(p);
    p = kwl_calloc(0, 5);
    CHECK(p != NULL);
    kwl_free(p);

    p = kwl_realloc(NULL, 20);
    CHECK(p != NULL);
    for (i = 0; p && i < 20; i++)
        p[i] = (char)i;
    q = kwl_realloc(p, 100);
    CHECK(q != NULL && q != p && q[0] == 0 && q[19] == 19);
    p = kwl_realloc(q, 8);
    CHECK(p != NULL && p[0] == 0 && p[7] == 7);
    CHECK(kwl_realloc(p, LARGEST) == NULL && p[7] == 7);
    kwl_free(p);
    p = kwl_malloc(LARGEST);
    CHECK(p != NULL);
    kwl_free(p);
    CHECK(kwl_locked == 0);
}

/* Random calls. Every block keeps its pattern, none overlaps another one, and in the end the heap is whole.
 * 무작위로 호출한다. 모든 블록이 자기 패턴을 유지하고 서로 겹치지 않으며 마지막에는 힙이 하나로 합쳐져야 한다. */
static void test_heap_random(void)
{
    struct { unsigned char *p; uint32_t n; } b[16];
    uint32_t i, k, n, r = 7, bad = 0, given = 0;
    unsigned char *p;

    memset(b, 0, sizeof(b));
    for (i = 0; i < 20000 && bad == 0; i++) {
        k = rnd(&r) % 16u;
        for (n = 0; b[k].p && n < b[k].n; n++)
            bad += b[k].p[n] != (unsigned char)(k * 16u + n % 13u);
        n = rnd(&r) % 60u;
        if (b[k].p && (rnd(&r) & 1u)) {
            kwl_free(b[k].p);
            b[k].p = NULL;
            continue;
        }
        p = kwl_realloc(b[k].p, n);
        if (!p)
            continue;
        given++;
        bad += ((uintptr_t)p & 7u) != 0 || (const char *)p < kwl_heap || (const char *)p + n > kwl_heap + KWL_HEAP_BYTES - 4;
        b[k].p = p;
        b[k].n = n;
        while (n--)
            p[n] = (unsigned char)(k * 16u + n % 13u);
    }
    CHECK(bad == 0 && given > 1000);
    for (k = 0; k < 16; k++)
        kwl_free(b[k].p);
    p = kwl_malloc(LARGEST);
    CHECK(p != NULL);
    kwl_free(p);
}

KW_TESTS_BEGIN
    KW_TEST(test_libc_strtol)
    KW_TEST(test_libc_atoi)
    KW_TEST(test_libc_strings)
    KW_TEST(test_heap_blocks)
    KW_TEST(test_heap_calloc_realloc)
    KW_TEST(test_heap_random)
KW_TESTS_END

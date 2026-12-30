/* kw_vfmt(): every conversion against its expected text and against snprintf() of the host, the two kinds of output
 * (a buffer that is emptied, a buffer that ends), and what must not be read or written.
 * kw_vfmt()의 각 변환을 예상 텍스트 및 호스트 snprintf()와 비교한다. 비우며 쓰는 버퍼와 끝에서 멈추는 버퍼의 두 출력 방식,
 * 읽거나 쓰면 안 되는 곳도 검사한다. */
#include <limits.h>
#include <kw/fmt.h>
#include <kw/kw_err.h>
#include "kw_test.h"

#define GUARD 0x5A

/* As kw_vsnprintf() does it: no flush(), one byte kept back for the NUL.
 * kw_vsnprintf()처럼 flush() 없이 NUL을 위해 한 바이트를 남긴다. */
static int to_string(char *buf, uint32_t size, const char *fmt, ...)
{
    uint32_t cap = size - 1 < 65535u ? size - 1 : 65535u;
    struct kw_fmt_out o = { buf, 0, (uint16_t)cap, NULL, NULL };
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = kw_vfmt(&o, fmt, ap);
    va_end(ap);
    CHECK(o.len == ((uint32_t)n < cap ? (uint32_t)n : cap));
    buf[o.len] = 0;
    return n;
}

/* As kw_vprint() does it: pieces of at most `cap` characters to a writer that can fail.
 * kw_vprint()처럼 실패할 수 있는 출력 함수에 최대 cap자씩 넘긴다. */
struct sink {
    struct kw_fmt_out o;
    char buf[32];
    char text[512];                     /* what the writer got / 출력 함수가 받은 내용 */
    uint32_t total, calls, empty;       /* characters; writes; calls of flush() with nothing in the buffer
                                         * 문자 수, 쓰기 횟수, 빈 버퍼로 flush()를 호출한 횟수 */
    uint32_t size[64];                  /* of every write / 각 쓰기에 해당하는 값 */
    uint32_t fail_at;                   /* number of the write that fails, from 1; 0: none
                                         * 실패할 쓰기의 번호다. 1부터 세며 0이면 실패하지 않는다. */
    int err;
};

static int sink_flush(struct kw_fmt_out *o)
{
    struct sink *k = (struct sink *)o->ctx;
    uint32_t len = o->len;

    CHECK(o == &k->o && len <= o->cap);
    o->len = 0;
    if (len == 0) {
        k->empty++;
        return k->err;
    }
    if (k->err == 0 && ++k->calls == k->fail_at)
        k->err = -1;
    if (k->err)
        return k->err;
    k->size[(k->calls - 1) % 64] = len;
#ifdef FMT_LOSSY_SINK
    if (len == o->cap)
        len--;
#endif
    if (k->total + len < sizeof(k->text))
        memcpy(k->text + k->total, o->buf, len);
    k->total += len;
    return 0;
}

static int to_sink(struct sink *k, uint32_t cap, uint32_t fail_at, const char *fmt, ...)
{
    va_list ap;
    int n;

    memset(k, 0, sizeof(*k));
    k->o.buf = k->buf;
    k->o.cap = (uint16_t)cap;
    k->o.flush = sink_flush;
    k->o.ctx = k;
    k->fail_at = fail_at;
    va_start(ap, fmt);
    n = kw_vfmt(&k->o, fmt, ap);
    va_end(ap);
    CHECK(k->o.len == 0);               /* the last flush() has emptied it / 마지막 flush()에서 비웠다. */
    return k->err ? -1 : n;
}

/* The two calls above kw_vfmt(). Without the attribute of kw_snprintf(): the texts hold formats that the compiler warns of.
 * kw_vfmt()를 호출하는 상위 함수 두 개다. 텍스트에 컴파일러가 경고하는 형식이 있어 kw_snprintf()의 속성을 뺀다. */
static int (*text_of)(char *buf, size_t size, const char *fmt, ...) = kw_snprintf;

static char printed[600];
static uint32_t printed_len, print_calls, print_fail;           /* print_fail: number of the call that fails, from 1; 0: none
                                                                 * print_fail은 실패할 호출의 번호다. 1부터 세며 0이면 실패하지
                                                                 * 않는다. */

static int print_piece(void *ctx, const char *buf, uint32_t len)
{
    CHECK(ctx == printed && len >= 1u && len <= 32u);
    if (++print_calls == print_fail)
        return KW_EIO;
    CHECK(print_fail == 0u || print_calls < print_fail);        /* no piece behind the one that failed
                                                                 * 실패한 조각 뒤에는 더 보내지 않는다. */
    if (printed_len + len <= sizeof(printed))
        memcpy(printed + printed_len, buf, len);
    printed_len += len;
    return (int)len;                                            /* a positive result is no error / 양수 결과는 오류가 아니다. */
}

static int no_writer(const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = kw_vprint(NULL, NULL, fmt, ap);
    va_end(ap);
    return n;
}

static int print_text(const char *fmt, ...)
{
    va_list ap;
    int n;

    printed_len = print_calls = 0;
    va_start(ap, fmt);
    n = kw_vprint(print_piece, printed, fmt, ap);
    va_end(ap);
    return n;
}

/* The text and the returned length, through both kinds of output and through the two calls above them.
 * 두 출력 방식과 그 위의 호출 두 개를 거쳐 텍스트와 반환 길이를 확인한다. */
#define EXPECT_TEXT(want, ...) do { \
        char b_[128]; \
        struct sink k_; \
        CHECK(to_string(b_, sizeof(b_), __VA_ARGS__) == (int)strlen(want) && strcmp(b_, want) == 0); \
        CHECK(to_sink(&k_, 7, 0, __VA_ARGS__) == (int)strlen(want) && strcmp(k_.text, want) == 0); \
        CHECK(text_of(b_, sizeof(b_), __VA_ARGS__) == (int)strlen(want) && strcmp(b_, want) == 0); \
        CHECK(print_text(__VA_ARGS__) == (int)strlen(want) && printed_len == strlen(want) && memcmp(printed, want, printed_len) == 0); \
    } while (0)

static void test_fmt_conversions(void)
{
#include "fmt_texts.h"
}

static void test_fmt_unknown(void)
{
    char tail[3] = { '%', 'd', 0 };

    EXPECT_TEXT("%q rest %d", "%q rest %d", 1);
    EXPECT_TEXT("1 %5.2f and %s", "%d %5.2f and %s", 1);
    EXPECT_TEXT("%", "%");
    EXPECT_TEXT("50 %-08", "%d %-08", 50);
    EXPECT_TEXT("%l", "%l");
    EXPECT_TEXT("%lq", "%lq");
    tail[1] = 0;                        /* nothing behind the end of the format is looked at
                                         * 형식 문자열이 끝난 뒤는 전혀 읽지 않는다. */
    tail[2] = 'd';
    EXPECT_TEXT("%", tail);
#if !KW_CFG_FMT_LL
    EXPECT_TEXT("1 %lld %d", "%d %lld %d", 1, 2ll, 3);
    EXPECT_TEXT("%llx", "%llx", 2ull);
#endif
}

#if KW_CFG_FMT_LL
static void test_fmt_64(void)
{
    EXPECT_TEXT("9223372036854775807", "%lld", LLONG_MAX);
    EXPECT_TEXT("-9223372036854775808", "%lld", LLONG_MIN);
    EXPECT_TEXT("-00009223372036854775808", "%024lld", LLONG_MIN);
    EXPECT_TEXT("18446744073709551615", "%llu", ULLONG_MAX);
    EXPECT_TEXT("123456789abcdef0 123456789ABCDEF0", "%llx %llX", 0x123456789abcdef0ull, 0x123456789abcdef0ull);
    EXPECT_TEXT("1 4294967296 2", "%d %lli %d", 1, 4294967296ll, 2);
    EXPECT_TEXT("-1 4294967295 ffffffff -1", "%d %u %x %lld", -1, UINT_MAX, UINT_MAX, -1ll);
    EXPECT_TEXT("-1 -2147483648", "%ld %d", -1l, INT_MIN);
}
#endif

/* snprintf(NULL, 0, ...): the length alone.
 * snprintf(NULL, 0, ...)은 길이만 구한다. */
static int to_nothing(const char *fmt, ...)
{
    struct kw_fmt_out o = { NULL, 0, 0, NULL, NULL };
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = kw_vfmt(&o, fmt, ap);
    va_end(ap);
    return n;
}

static void test_fmt_truncation(void)
{
    static const char want[] = "ab-0042|str   |   cyz";
    const uint32_t len = sizeof(want) - 1;
    char buf[40];
    uint32_t size, i;

    for (size = 1; size < 32; size++) {
        memset(buf, GUARD, sizeof(buf));
        CHECK(to_string(buf, size, "ab%05d|%-6s|%4xyz", -42, "str", 0xcu) == (int)len);
        CHECK(strncmp(buf, want, size - 1) == 0);
        CHECK(strlen(buf) == (size - 1 < len ? size - 1 : len));
        for (i = size; i < sizeof(buf); i++)
            CHECK(buf[i] == GUARD);
    }
    {
        static char big[70000];
        CHECK(to_string(big, sizeof(big), "%66000d", 1) == 66000);          /* counted beyond 65,535 / 65,535를 넘어 계속 센다. */
        CHECK(strlen(big) == 65535);
    }
    CHECK(to_nothing("%s: %d", "no buffer", 12) == 13);
}

static void test_fmt_flush(void)
{
    struct sink k;
    char want[128];
    uint32_t cap, i;

    CHECK(to_sink(&k, 32, 0, "%070d", 1) == 70);                /* as a printf() of 70 characters
                                                                 * 문자 70개를 출력하는 printf()처럼 처리한다. */
    CHECK(k.calls == 3 && k.size[0] == 32 && k.size[1] == 32 && k.size[2] == 6 && k.empty == 0);
    CHECK(to_sink(&k, 32, 0, "%64s", "x") == 64);               /* no call for nothing behind a full buffer
                                                                 * 버퍼가 꽉 찼고 뒤에 아무것도 없으면 빈 호출을 하지 않는다. */
    CHECK(k.calls == 2 && k.size[1] == 32 && k.empty == 0);
    CHECK(to_sink(&k, 32, 0, "%s", "") == 0);
    CHECK(k.calls == 0 && k.empty == 1);                        /* the one call at the end / 끝에서 한 번 호출한다. */
    CHECK(to_sink(&k, 32, 0, "%d\n", 12345) == 6 && k.calls == 1);

    for (i = 1; i <= 3; i++) {                                  /* the first, a middle and the last write fail
                                                                 * 첫 번째, 중간, 마지막 쓰기를 각각 실패시킨다. */
        CHECK(to_sink(&k, 32, i, "%070d", 1) == -1);
        CHECK(k.calls == i && k.total == 32 * (i - 1));
    }
    for (cap = 1; cap <= sizeof(k.buf); cap++) {                /* where the pieces end does not show
                                                                 * 조각의 경계가 드러나지 않는다. */
        snprintf(want, sizeof(want), "%-9s|%08d|%.4s|%3u%%\n", "name", -1234, "abcdef", 7u);
        CHECK(to_sink(&k, cap, 0, "%-9s|%08d|%.4s|%3u%%\n", "name", -1234, "abcdef", 7u) == (int)strlen(want));
        CHECK(strcmp(k.text, want) == 0);
        CHECK(k.calls == (strlen(want) + cap - 1) / cap);
    }
}

static int stuck_flush(struct kw_fmt_out *o)
{
    (*(uint32_t *)o->ctx)++;
    return -1;
}

/* A flush() that does not empty the buffer: nothing is written behind its end and the call returns.
 * flush()가 버퍼를 비우지 않아도 끝을 넘어 쓰지 않고 호출이 반환한다. */
static int to_stuck(char *buf, uint32_t cap, uint32_t *calls, const char *fmt, ...)
{
    struct kw_fmt_out o = { buf, 0, (uint16_t)cap, stuck_flush, calls };
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = kw_vfmt(&o, fmt, ap);
    va_end(ap);
    CHECK(o.len == cap);
    return n;
}

static void test_fmt_stuck(void)
{
    char buf[8];
    uint32_t calls = 0;

    memset(buf, GUARD, sizeof(buf));
    CHECK(to_stuck(buf, 4, &calls, "%100d%s", 1, "abc") == 103);
    CHECK(memcmp(buf, "    ZZZZ", 8) == 0 && GUARD == 'Z' && calls >= 1);
    CHECK(to_stuck(buf, 0, &calls, "%d", 1) == 1 && buf[0] == ' ');
}

/* 20,000 random conversions against snprintf() of the host.
 * 무작위 변환 20,000건을 호스트의 snprintf()와 비교한다. */
static void test_fmt_random(void)
{
    static const char conv[] = "diuxXcs%";
    uint32_t seed = 0x1234567u, i, bad = 0;

    for (i = 0; i < 20000; i++) {
        char fmt[24], got[128], want[128];
        uint32_t r, v;
        int n = 0, width, star, w, g;
        char c;

        seed = seed * 1664525u + 1013904223u;
        r = seed >> 8;
        seed = seed * 1664525u + 1013904223u;
        v = seed >> (r % 32);
        c = conv[r >> 5 & 7];
        width = (int)(r >> 8) % 24;
        star = r >> 13 & 1;
        if (c == '%')
            width = star = 0;
        fmt[n++] = '<';
        fmt[n++] = '%';
        if ((r >> 14 & 1) && c != '%')
            fmt[n++] = '-';
        else if ((r >> 15 & 1) && c != 's' && c != 'c' && c != '%')
            fmt[n++] = '0';                                     /* undefined in C for the others
                                                                 * 그 외의 경우 C에서 동작이 정의되지 않는다. */
        if (star)
            fmt[n++] = '*';
        else if (width)
            n += snprintf(fmt + n, 4, "%d", width);
        if (c == 's' && (r >> 16 & 1))
            n += snprintf(fmt + n, 4, ".%u", r >> 17 & 7);
        fmt[n++] = c;
        fmt[n++] = '>';
        fmt[n] = 0;
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
        if (c == 's') {
            const char *s = &"abcdefghij"[v % 11];
            w = star ? snprintf(want, sizeof(want), fmt, width, s) : snprintf(want, sizeof(want), fmt, s);
            g = star ? to_string(got, sizeof(got), fmt, width, s) : to_string(got, sizeof(got), fmt, s);
        } else {
            if (c == 'c')
                v = 'a' + v % 26;
            w = star ? snprintf(want, sizeof(want), fmt, width, v) : snprintf(want, sizeof(want), fmt, v);
            g = star ? to_string(got, sizeof(got), fmt, width, v) : to_string(got, sizeof(got), fmt, v);
        }
#pragma GCC diagnostic pop
        if (w != g || strcmp(want, got) != 0) {
            if (bad++ == 0)
                printf("  '%s' of %u: '%s', snprintf() has '%s'\n", fmt, v, got, want);
        }
    }
    CHECK(bad == 0);
}

/* kw_vsnprintf() for every size against the host, kw_vprint() at the borders of its buffer, and the first error of put().
 * 모든 크기에서 kw_vsnprintf()를 호스트와 비교하고 버퍼 경계에서 kw_vprint()와 put()의 첫 오류를 확인한다. */
static void test_text_calls(void)
{
    static const char *const formats[] = { "%s", "x%d", "%-10s|", "%s%%" };
    char have[64], want[64];
    size_t size;
    uint32_t i, n;

    CHECK(no_writer("") == KW_EINVAL && no_writer("data") == KW_EINVAL);
    for (size = 0; size < 24; size++) {
        memset(have, GUARD, sizeof(have));
        memset(want, GUARD, sizeof(want));
        CHECK(kw_snprintf(have, size, "%s=%d/%04x", "level", -17, 0xabu) == snprintf(want, size, "%s=%d/%04x", "level", -17, 0xabu));
        CHECK(memcmp(have, want, sizeof(have)) == 0);
    }
    CHECK(kw_snprintf(NULL, 0, "%s", formats[2]) == 6);
    CHECK(text_of(have, 70000, "%s", "whole") == 5 && strcmp(have, "whole") == 0);      /* larger than the formatter counts
         * 포매터가 세는 범위보다 크다. */
    for (n = 0; n <= 100u; n++) {
        CHECK(print_text("%*s", (int)n, "") == (int)n && printed_len == n && print_calls == (n + 31u) / 32u);
        for (i = 0; i < n; i++)
            CHECK(printed[i] == ' ');
    }
    for (print_fail = 1; print_fail <= 4u; print_fail++)
        CHECK(print_text("%100s", "") == KW_EIO && print_calls == print_fail && printed_len == 32u * (print_fail - 1u));
    print_fail = 0;
}

KW_TESTS_BEGIN
    KW_TEST(test_fmt_conversions)
    KW_TEST(test_fmt_unknown)
#if KW_CFG_FMT_LL
    KW_TEST(test_fmt_64)
#endif
    KW_TEST(test_fmt_truncation)
    KW_TEST(test_fmt_flush)
    KW_TEST(test_fmt_stuck)
    KW_TEST(test_fmt_random)
    KW_TEST(test_text_calls)
KW_TESTS_END

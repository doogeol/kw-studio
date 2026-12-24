/* kw_vfmt(): every conversion against its expected text and against snprintf() of the host, the two kinds of output
 * (a buffer that is emptied, a buffer that ends), and what must not be read or written. */
#include <limits.h>
#include <kw/fmt.h>
#include "kw_test.h"

#define GUARD 0x5A

/* As vsnprintf() of the POSIX layer does it: no flush(), one byte kept back for the NUL. */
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

/* As printf() of the POSIX layer does it: pieces of at most `cap` characters to a writer that can fail. */
struct sink {
    struct kw_fmt_out o;
    char buf[32];
    char text[512];                     /* what the writer got */
    uint32_t total, calls, empty;       /* characters; writes; calls of flush() with nothing in the buffer */
    uint32_t size[64];                  /* of every write */
    uint32_t fail_at;                   /* number of the write that fails, from 1; 0: none */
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
    CHECK(k->o.len == 0);               /* the last flush() has emptied it */
    return k->err ? -1 : n;
}

/* The text and the returned length, through both kinds of output. */
#define EXPECT_TEXT(want, ...) do { \
        char b_[128]; \
        struct sink k_; \
        CHECK(to_string(b_, sizeof(b_), __VA_ARGS__) == (int)strlen(want) && strcmp(b_, want) == 0); \
        CHECK(to_sink(&k_, 7, 0, __VA_ARGS__) == (int)strlen(want) && strcmp(k_.text, want) == 0); \
    } while (0)

static void test_fmt_conversions(void)
{
    static const char open_end[3] = { 'a', 'b', 'c' };          /* no NUL */

    EXPECT_TEXT("[3|y|  -42|7    |00ab|z|%]", "[%d|%s|%5d|%-5u|%04x|%c|%%]", 3, "y", -42, 7u, 0xabu, 'z');
    EXPECT_TEXT("", "%s", "");
    EXPECT_TEXT("plain", "plain");
    EXPECT_TEXT("0", "%d", 0);
    EXPECT_TEXT("-1", "%i", -1);
    EXPECT_TEXT("2147483647 -2147483648", "%d %d", INT_MAX, INT_MIN);
    EXPECT_TEXT("4294967295", "%u", UINT_MAX);
    EXPECT_TEXT("0 ffffffff", "%x %x", 0u, UINT_MAX);
    EXPECT_TEXT("deadbeef DEADBEEF", "%x %X", 0xdeadbeefu, 0xdeadbeefu);
    EXPECT_TEXT("9 a f 10 9 A F 10", "%x %x %x %x %X %X %X %X", 9u, 10u, 15u, 16u, 9u, 10u, 15u, 16u);
    /* zeros: the sign first */
    EXPECT_TEXT("-0042", "%05d", -42);
    EXPECT_TEXT("00042", "%05d", 42);
    EXPECT_TEXT("-42", "%03d", -42);
    EXPECT_TEXT("-42", "%02d", -42);
    EXPECT_TEXT("-42", "%0d", -42);
    EXPECT_TEXT("-2147483648", "%011d", INT_MIN);
    EXPECT_TEXT("-02147483648", "%012d", INT_MIN);
    EXPECT_TEXT("0000BEEF", "%08X", 0xbeefu);
    /* width and alignment */
    EXPECT_TEXT("[  -42][-42  ]", "[%5d][%-5d]", -42, -42);
    EXPECT_TEXT("[-42  ][-42  ]", "[%-05d][%0-5d]", -42, -42);
    EXPECT_TEXT("[   ab][ab   ][ab]", "[%5s][%-5s][%1s]", "ab", "ab", "ab");
    EXPECT_TEXT("[   ab]", "[%05s]", "ab");
    EXPECT_TEXT("[  z][z  ][  z]", "[%3c][%-3c][%03c]", 'z', 'z', 'z');
    EXPECT_TEXT("[        42]", "[%10u]", 42u);
    EXPECT_TEXT("[   7][7   ][7   ]", "[%*d][%*d][%-*d]", 4, 7, -4, 7, 4, 7);
    /* precision */
    EXPECT_TEXT("[abc][ab][][]", "[%.3s][%.3s][%.0s][%.s]", "abcdef", "ab", "abc", "abc");
    EXPECT_TEXT("[  abc][abc  ]", "[%5.3s][%-5.3s]", "abcdef", "abcdef");
    EXPECT_TEXT("[ab][abcdef]", "[%.*s][%.*s]", 2, "abcdef", -1, "abcdef");
    EXPECT_TEXT("[    ab]", "[%*.*s]", 6, 2, "abcdef");
    EXPECT_TEXT("abc", "%.3s", open_end);
    EXPECT_TEXT("[(null)][(nu]", "[%s][%.3s]", (const char *)NULL, (const char *)NULL);
    EXPECT_TEXT("[   42]", "[%5.3d]", 42);                      /* no meaning for a number here */
    /* lengths, pointer */
    EXPECT_TEXT("-5 6 7 8 9", "%ld %lu %zu %hu %hhu", (long)-5, 6ul, (size_t)7, 8u, 9u);
    EXPECT_TEXT("0000beef", "%p", (void *)0xbeef);
    EXPECT_TEXT("00000000 12345678", "%p %-12p", NULL, (void *)0x12345678);
    EXPECT_TEXT("100%", "%d%%", 100);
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
    tail[1] = 0;                        /* nothing behind the end of the format is looked at */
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

/* snprintf(NULL, 0, ...): the length alone. */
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
        CHECK(to_string(big, sizeof(big), "%66000d", 1) == 66000);          /* counted beyond 65,535 */
        CHECK(strlen(big) == 65535);
    }
    CHECK(to_nothing("%s: %d", "no buffer", 12) == 13);
}

static void test_fmt_flush(void)
{
    struct sink k;
    char want[128];
    uint32_t cap, i;

    CHECK(to_sink(&k, 32, 0, "%070d", 1) == 70);                /* as a printf() of 70 characters */
    CHECK(k.calls == 3 && k.size[0] == 32 && k.size[1] == 32 && k.size[2] == 6 && k.empty == 0);
    CHECK(to_sink(&k, 32, 0, "%64s", "x") == 64);               /* no call for nothing behind a full buffer */
    CHECK(k.calls == 2 && k.size[1] == 32 && k.empty == 0);
    CHECK(to_sink(&k, 32, 0, "%s", "") == 0);
    CHECK(k.calls == 0 && k.empty == 1);                        /* the one call at the end */
    CHECK(to_sink(&k, 32, 0, "%d\n", 12345) == 6 && k.calls == 1);

    for (i = 1; i <= 3; i++) {                                  /* the first, a middle and the last write fail */
        CHECK(to_sink(&k, 32, i, "%070d", 1) == -1);
        CHECK(k.calls == i && k.total == 32 * (i - 1));
    }
    for (cap = 1; cap <= sizeof(k.buf); cap++) {                /* where the pieces end does not show */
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

/* A flush() that does not empty the buffer: nothing is written behind its end and the call returns. */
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

/* 20,000 random conversions against snprintf() of the host. */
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
            fmt[n++] = '0';                                     /* undefined in C for the others */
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
KW_TESTS_END

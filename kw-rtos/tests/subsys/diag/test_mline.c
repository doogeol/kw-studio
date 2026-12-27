/* Machine lines (kw/mline.h). The checks of the fixed lines were made with zlib.crc32() of Python.
 * 기계 판독용 줄(kw/mline.h)을 검사한다. 고정된 줄의 검사값은 Python의 zlib.crc32()로 만들었다. */
#include <kw/crc.h>
#include <kw/mline.h>
#include "kw_test.h"

static const char *line_of(struct kw_mline *m)
{
    uint32_t n = kw_mline_end(m);

    CHECK(n == strlen(m->buf) && n == m->len && n <= KW_MLINE_MAX - 1u);
    return m->buf;
}

/* A reader of its own: 1 if the check fits and every field is one that the format allows; the last string goes to `text`.
 * 독립적인 판독 함수다. 검사값이 맞고 모든 필드가 형식에 맞으면 1을 반환한다. 마지막 문자열은 `text`에 넣는다. */
static int parse(const char *s, char *text, uint32_t *text_len, int *cut)
{
    const char *star = strrchr(s, '*');
    char want[8];

    *text_len = 0;
    *cut = 0;
    if (strncmp(s, "$K", 2) != 0 || star == NULL || strlen(star) != 6u || star[5] != '\n')
        return 0;
    snprintf(want, sizeof(want), "*%04x\n", (unsigned)(kw_crc32(0, s + 1, (uint32_t)(star - s - 1)) & 0xFFFFu));
    if (strcmp(star, want) != 0)
        return 0;
    for (s += 3; s < star; ) {
        if (*s++ != ',')
            return 0;
        if (*s != '"') {
            while (s < star && *s != ',')
                s++;
            continue;
        }
        for (s++; s < star && *s != '"'; s++) {
            unsigned v = (unsigned char)*s;

            if (v < 0x20u || v > 0x7Eu)
                return 0;
            if (v == '\\') {
                if (sscanf(s + 1, "%2x", &v) != 1)
                    return 0;
                s += 2;
            }
            text[(*text_len)++] = (char)v;
        }
        if (*s++ != '"')
            return 0;
        if (*s == '~') {
            *cut = 1;
            s++;
        }
        if (s != star)                  /* the last field / 마지막 필드 */
            return 0;
    }
    return 1;
}

static void test_mline_fixed(void)
{
    struct kw_mline m;

    kw_mline_begin(&m, 'X');
    kw_mline_hex(&m, 0);
    kw_mline_hex(&m, 0x80);
    CHECK(strcmp(line_of(&m), "$KX,0,80*7d10\n") == 0 && m.cut == 0);
    kw_mline_begin(&m, 'S');
    kw_mline_word(&m, "core");
    kw_mline_hex(&m, 0xFFFFFFFFu);
    kw_mline_hex(&m, 0x10);
    kw_mline_str(&m, "a \"b\"\\\n\x80", 99);
    CHECK(strcmp(line_of(&m), "$KS,core,ffffffff,10,\"a \\22b\\22\\5c\\0a\\80\"*87e1\n") == 0 && m.cut == 0);
    kw_mline_begin(&m, 'Z');
    CHECK(strcmp(line_of(&m), "$KZ*3cdb\n") == 0);
}

static void test_mline_hex(void)
{
    struct kw_mline m;
    uint32_t i, v;
    char want[16];

    for (i = 0; i < 32u; i++)
        for (v = 1u << i; v != 0u; v = v == 1u << i ? (1u << i) - 1u : 0u) {
            kw_mline_begin(&m, 'A');
            kw_mline_hex(&m, v);
            snprintf(want, sizeof(want), "$KA,%x*", (unsigned)v);
            CHECK(strncmp(line_of(&m), want, strlen(want)) == 0);
        }
}

static void test_mline_bytes(void)
{
    struct kw_mline m;
    char s[2] = "", text[KW_MLINE_MAX];
    uint32_t c, len;
    int cut;

    for (c = 1; c < 256u; c++) {
        s[0] = (char)c;
        kw_mline_begin(&m, 'L');
        kw_mline_str(&m, s, 1);
        CHECK(parse(line_of(&m), text, &len, &cut) && len == 1u && text[0] == s[0] && cut == 0);
    }
}

/* Every way to append at every fill level: the line stays a line, and what is missing is marked.
 * 모든 채움 수준에서 모든 추가 방식을 시험한다. 줄 형식은 유지하고 빠진 내용은 표시한다. */
static void test_mline_full(void)
{
    static const char long_text[] = "0123456789012345678901234567890123456789012345678901234567890123456789"
                                    "0123456789012345678901234567890123456789012345678901234567890123456789";
    static const char escapes[] = "\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n";
    struct { struct kw_mline m; uint8_t guard[8]; } x;
    char text[KW_MLINE_MAX], word[KW_MLINE_MAX + 8];
    uint32_t fill, kind, len, before;
    int cut;

    for (fill = 0; fill < KW_MLINE_MAX; fill++)
        for (kind = 0; kind < 6u; kind++) {
            const char *s = kind == 3u ? escapes : kind == 4u ? "" : long_text;

            memset(&x, 0xA5, sizeof(x));
            memset(word, 'w', fill);
            word[fill] = '\0';
            kw_mline_begin(&x.m, 'T');
            kw_mline_word(&x.m, word);
            before = x.m.len;
            if (kind == 0u)
                kw_mline_hex(&x.m, 0x12345678u);
            else if (kind == 1u)
                kw_mline_word(&x.m, "abcdefghijk");
            else if (kind != 5u)
                kw_mline_str(&x.m, s, kind == 2u ? 3u : 1000u);
            CHECK(x.m.len <= KW_MLINE_MAX - 7u && x.m.len >= before);
            CHECK(parse(line_of(&x.m), text, &len, &cut) && x.m.buf[x.m.len] == '\0');
            CHECK(x.guard[0] == 0xA5 && memcmp(x.guard, x.guard + 1, 7) == 0);
            if (kind == 2u && len == 3u)
                CHECK(memcmp(text, "012", 3) == 0 && cut == 0);
            if (kind == 2u || kind == 3u) {
                CHECK(len == 0u || memcmp(text, s, len) == 0);
                CHECK(cut == 0 || x.m.cut == 1);
                CHECK(x.m.cut == 1 || len == (kind == 2u ? 3u : strlen(escapes)));
            }
            if (fill < 100u && kind != 3u && kind != 2u)
                CHECK(x.m.cut == 0);
            if (kind == 3u)
                CHECK(cut == 1 || x.m.len == before + 6u);      /* always too long: marked, or not there at all
                                                                 * 항상 너무 길어서 표시하거나 통째로 생략한다 */
        }
}

KW_TESTS_BEGIN
    KW_TEST(test_mline_fixed)
    KW_TEST(test_mline_hex)
    KW_TEST(test_mline_bytes)
    KW_TEST(test_mline_full)
KW_TESTS_END

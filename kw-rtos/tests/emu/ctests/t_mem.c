/* memcpy, memmove, memset, memcmp, strlen, strcmp and strcpy written here (byte loops and word-at-a-time
 * versions), tried at every alignment and length around the word boundaries, with overlap for memmove.
 * 여기서 memcpy, memmove, memset, memcmp, strlen, strcmp, strcpy를 바이트 루프와 워드 단위 방식으로 구현한다. 워드 경계 주변의
 * 모든 정렬과 길이로 시험하고 memmove는 영역이 겹칠 때도 시험한다. */
#include "out.h"

#define SIZE 96
static uint8_t src[SIZE], dst[SIZE], ref[SIZE];

static NOINLINE void *copy_bytes(void *d, const void *s, size_t n)
{
    uint8_t *to = d;
    const uint8_t *from = s;
    while (n--)
        *to++ = *from++;
    return d;
}

static NOINLINE void *copy_words(void *d, const void *s, size_t n)     /* aligns the destination first
     * 먼저 목적지를 정렬한다. */
{
    uint8_t *to = d;
    const uint8_t *from = s;
    while (n && ((uintptr_t)to & 3)) {
        *to++ = *from++;
        n--;
    }
    if (!((uintptr_t)from & 3)) {
        uint32_t *wto = (uint32_t *)(void *)to;
        const uint32_t *wfrom = (const uint32_t *)(const void *)from;
        for (; n >= 4; n -= 4)
            *wto++ = *wfrom++;
        to = (uint8_t *)wto;
        from = (const uint8_t *)wfrom;
    }
    while (n--)
        *to++ = *from++;
    return d;
}

static NOINLINE void *move_bytes(void *d, const void *s, size_t n)
{
    uint8_t *to = d;
    const uint8_t *from = s;
    if (to < from) {
        while (n--)
            *to++ = *from++;
    } else if (to > from) {
        to += n;
        from += n;
        while (n--)
            *--to = *--from;
    }
    return d;
}

static NOINLINE void *fill_bytes(void *d, int c, size_t n)
{
    uint8_t *to = d;
    while (n && ((uintptr_t)to & 3)) {
        *to++ = (uint8_t)c;
        n--;
    }
    uint32_t word = (uint8_t)c * 0x01010101u;
    for (; n >= 4; n -= 4, to += 4)
        *(uint32_t *)(void *)to = word;
    while (n--)
        *to++ = (uint8_t)c;
    return d;
}

static NOINLINE int compare_bytes(const void *a, const void *b, size_t n)
{
    const uint8_t *x = a, *y = b;
    for (; n; n--, x++, y++)
        if (*x != *y)
            return *x < *y ? -1 : 1;
    return 0;
}

static NOINLINE size_t length(const char *s)
{
    const char *end = s;
    while (*end)
        end++;
    return (size_t)(end - s);
}

static NOINLINE int compare_strings(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (uint8_t)*a < (uint8_t)*b ? -1 : (uint8_t)*a > (uint8_t)*b;
}

static NOINLINE char *copy_string(char *d, const char *s)
{
    char *to = d;
    while ((*to++ = *s++) != 0)
        ;
    return d;
}

static uint32_t hash_all(const uint8_t *p)
{
    uint32_t h = 0;
    for (int i = 0; i < SIZE; i += 4)
        h = mix(h, (uint32_t)p[i] | (uint32_t)p[i + 1] << 8 | (uint32_t)p[i + 2] << 16 | (uint32_t)p[i + 3] << 24);
    return h;
}

static void reset(void)
{
    for (int i = 0; i < SIZE; i++) {
        src[i] = (uint8_t)(i * 7 + 1);
        dst[i] = ref[i] = (uint8_t)(0xA0 ^ i);
    }
}

int test_main(void)
{
    uint32_t hcopy = 0, hmove = 0, hfill = 0, hcmp = 0;
    int bad = 0;
    for (unsigned from = 0; from < 5; from++)
        for (unsigned to = 0; to < 5; to++)
            for (unsigned n = 0; n < (QUICK ? 14u : 37u); n++) {
                reset();
                copy_bytes(ref + 8 + to, src + from, n);
                copy_words(dst + 8 + to, src + from, n);
                bad += compare_bytes(dst, ref, SIZE) != 0;
                hcopy = mix(hcopy, hash_all(dst));

                reset();
                copy_bytes(dst, src, SIZE);
                move_bytes(dst + 8 + to, dst + 8 + from, n);            /* overlapping, both directions
                     * 양방향으로 겹치는 경우 */
                for (unsigned i = 0; i < n; i++)
                    bad += dst[8 + to + i] != src[8 + from + i];
                hmove = mix(hmove, hash_all(dst));

                fill_bytes(dst + to, (int)(from * 16 + n), n + from);
                hfill = mix(hfill, hash_all(dst));
                hcmp = mix(hcmp, (uint32_t)compare_bytes(dst + from, src + to, n));
            }
    out_kv("copy", hcopy);
    out_kv("move", hmove);
    out_kv("fill", hfill);
    out_kv("compare", hcmp);
    out_kv("bad", (uint32_t)bad);

    static const char *const words[] = { "", "a", "ab", "abc", "abd", "b", "abcdefgh", "abcdefgi", "\x80", "~" };
    char text[40];
    uint32_t h = 0;
    for (unsigned i = 0; i < 10; i++)
        for (unsigned j = 0; j < 10; j++) {
            copy_string(text, words[i]);
            copy_string(text + length(text), words[j]);
            h = mix(h, (uint32_t)length(text) << 8 | (uint8_t)text[0]);
            h = mix(h, (uint32_t)compare_strings(words[i], words[j]));
            h = mix(h, (uint32_t)compare_strings(text, words[i]));
        }
    out_kv("strings", h);
    return bad != 0;
}

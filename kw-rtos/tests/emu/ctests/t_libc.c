/* lib/libc/string.c against the C library of the host: the Cortex-M0 build calls the routines of kw-rtos, the
 * host build those of its own library, and both must print the same.
 * lib/libc/string.c와 호스트의 C 라이브러리를 비교한다. Cortex-M0 빌드는 kw-rtos 함수를 호출하고 호스트 빌드는 자체 라이브러리
 * 함수를 호출한다. 두 출력이 같아야 한다. */
#include "out.h"

#if __STDC_HOSTED__
#include <string.h>
#else
/* Other names, because crt/out.c brings a memcpy() and a memset() for the compiler.
 * crt/out.c가 컴파일러용 memcpy()와 memset()을 제공하므로 다른 이름을 쓴다. */
#define memcpy  kw_memcpy
#define memmove kw_memmove
#define memset  kw_memset
#define memcmp  kw_memcmp
#define memchr  kw_memchr
#define strlen  kw_strlen
#define strcmp  kw_strcmp
#define strncmp kw_strncmp
#define strcpy  kw_strcpy
#define strncpy kw_strncpy
#define strchr  kw_strchr
#define strspn  kw_strspn
#define strcspn kw_strcspn
#pragma GCC optimize ("no-tree-loop-distribute-patterns")      /* as in lib/libc/CMakeLists.txt
                                                                * lib/libc/CMakeLists.txt와 같다. */
#include "../../../lib/libc/include/string.h"
#include "../../../lib/libc/string.c"
#endif

#define SIZE 48
static uint8_t a[SIZE], b[SIZE];
static uint32_t seed = 0x1234567u;

static uint32_t sum(uint32_t h)
{
    uint32_t i;
    for (i = 0; i < SIZE; i++)
        h = mix(mix(h, a[i]), b[i]);
    return h;
}

static uint32_t sign(int v) { return v < 0 ? 2u : v > 0 ? 1u : 0u; }

/* Position of p in the buffer base, or a number that is no position for NULL.
 * 버퍼 base에서 p의 위치다. NULL이면 실제 위치로 쓸 수 없는 수를 쓴다. */
static uint32_t at(const void *p, const void *base)
{
    return p ? (uint32_t)((const uint8_t *)p - (const uint8_t *)base) : 0xFFFFu;
}

/* Few different values, so that equal starts, matches and early ends are frequent; 0xC1 is negative as a char.
 * 시작 부분이 같거나 값이 일치하거나 일찍 끝나는 경우가 자주 나오도록 값의 종류를 줄인다. 0xC1은 char로 보면 음수다. */
static void fill(uint8_t *p, uint32_t ends)
{
    static const uint8_t some[] = { 'x', 'y', 0xC1, 0 };
    uint32_t i;
    for (i = 0; i < SIZE; i++)
        p[i] = some[rnd(&seed) % (ends ? 4u : 3u)];
    p[SIZE - 1] = 0;
}

static void memory(uint32_t rounds)
{
    uint32_t h = 0, i;
    for (i = 0; i < rounds; i++) {
        uint32_t n = rnd(&seed) % 17u, d = rnd(&seed) % 31u, s = rnd(&seed) % 31u;
        fill(a, 1);
        fill(b, 1);
        h = mix(h, at(memcpy(a + d, b + s, n), a));
        h = mix(sum(h), at(memmove(b + d, b + s, n), b));                    /* overlaps in two of five rounds
             * 다섯 번 중 두 번은 영역이 겹친다. */
        h = mix(sum(h), at(memset(a + s, (int)(rnd(&seed) | 0x100u), n), a));
        h = sum(h);
        h = mix(h, sign(memcmp(a + d, b + s, n)));
        h = mix(h, sign(memcmp(a + d, a + d, n)));
        h = mix(h, at(memchr(b + s, 0x1C1, n), b));
    }
    out_kv("memory", h);
}

/* Every short move between places 0 to 8 bytes apart, in both directions: the regions overlap in any way they can.
 * 0~8바이트 떨어진 위치 사이에서 짧은 이동을 모두 양방향으로 시험해 가능한 모든 중첩을 만든다. */
static void moves(void)
{
    uint32_t h = 0, i, n, d, s;
    for (n = 0; n <= 8; n++)
        for (d = 0; d <= 8; d++)
            for (s = 0; s <= 8; s++) {
                for (i = 0; i < 17; i++)
                    b[i] = (uint8_t)(i + 1);
                h = mix(h, at(memmove(b + d, b + s, n), b));
                for (i = 0; i < 17; i++)
                    h = mix(h, b[i]);
            }
    out_kv("moves", h);
}

static void strings(uint32_t rounds)
{
    static const char *const sets[] = { "", "x", "yx", "\xC1x", "zy\xC1x" };
    uint32_t h = 0, i;
    for (i = 0; i < rounds; i++) {
        uint32_t n = rnd(&seed) % 20u, s = rnd(&seed) % 24u;
        const char *set = sets[rnd(&seed) % 5u], *p = (const char *)b + s;
        fill(a, i & 1u);
        fill(b, i & 2u);
        b[SIZE - 20] = 0;
        h = mix(h, (uint32_t)strlen(p));
        h = mix(h, sign(strcmp((const char *)a, p)));
        h = mix(h, sign(strcmp(p, p)));
        h = mix(h, sign(strncmp((const char *)a, p, n)));
        h = mix(h, at(strchr(p, 'y'), b));
        h = mix(h, at(strchr(p, 0), b));
        h = mix(h, at(strchr(p, 0x1C1 - 0x200), b));
        h = mix(h, (uint32_t)strspn(p, set));
        h = mix(h, (uint32_t)strcspn(p, set));
        h = mix(h, at(strncpy((char *)a + 3, p, n), a));
        h = mix(sum(h), at(strcpy((char *)a + 5, p), a));
        h = sum(h);
    }
    out_kv("strings", h);
}

int test_main(void)
{
    uint32_t rounds = QUICK ? 30u : 150u;
    memory(rounds);
    moves();
    strings(rounds);
    return 0;
}

/* The string routines of kw-rtos, written for size. memcpy(), memmove() and memset() move words where the addresses
 * allow it, because message queues, file caches and frame buffers go through them; everything else is a byte loop.
 * 크기를 줄여 구현한 kw-rtos 문자열 함수다. 메시지 큐, 파일 캐시와 프레임 버퍼가 memcpy(), memmove(), memset()을 거치므로
 * 주소가 허용하면 워드씩 옮긴다. 그 밖에는 바이트 단위로 반복한다. */
#include <stdint.h>
#include <string.h>
#include <kw/kw_export.h>

KW_EXPORT_HEADER(libc, "string.h");
KW_EXPORT_HEADER(libc, "ctype.h");           /* inline functions, compiled into the module / 모듈에 컴파일해 넣는 인라인 함수 */
KW_EXPORT_HEADER(libc, "inttypes.h");        /* PRIu32 and its like / PRIu32와 비슷한 매크로 */

/* A word of whatever the memory holds: may_alias, because the callers' objects have types of their own.
 * 메모리에 담긴 내용의 한 워드다. 호출자의 객체마다 고유한 형식이 있어 may_alias를 쓴다. */
typedef uint32_t __attribute__((may_alias)) word_t;

/* Non-zero if a is no multiple of 4. A shift, because ARMv6-M has no instruction that tests against a constant.
 * a가 4의 배수가 아니면 0이 아니다. ARMv6-M에는 상수와 대조하는 명령이 없어 시프트를 쓴다. */
static inline uint32_t unaligned(uintptr_t a)
{
    return (uint32_t)a << 30;
}

/* A value that waits in one of r8 to r15. An overlapping memmove() needs a fifth register; GCC takes r4 and saves it at
 * the entry, also for the calls that go another way, although r12 is as free as r0 to r3.
 * r8~r15 중 하나에 잠시 둘 값이다. 영역이 겹치는 memmove()에는 다섯 번째 레지스터가 필요하다. r12도 r0~r3만큼 자유롭게 쓸 수
 * 있지만 GCC는 r4를 택해 함수 진입 시 저장한다. 다른 경로를 타는 호출도 마찬가지다. */
#ifdef __thumb__
#define PUT_ASIDE(place, value)   __asm__("mov %0, %1" : "=h"(place) : "r"(value))
#define TAKE_BACK(value, place)   __asm__("mov %0, %1" : "=r"(value) : "h"(place))
#else
#define PUT_ASIDE(place, value)   ((place) = (value))
#define TAKE_BACK(value, place)   ((value) = (place))
#endif

/* From the last byte to the first: a base and a falling index need no register beyond the four that a function may use
 * freely, so a short copy pays for no push and pop. Right for regions that do not overlap, and for d above s. Regions
 * that lie differently inside their words go byte by byte: ARMv6-M cannot load across a word border.
 * Changes here are measured by tests/emu/test_string.py.
 * 마지막 바이트부터 처음으로 복사한다. 기준 주소와 감소하는 인덱스를 쓰면 함수가 자유롭게 쓸 수 있는 레지스터 4개면 충분해
 * 짧은 복사에 push와 pop 비용이 들지 않는다. 영역이 겹치지 않거나 d가 s보다 높을 때 맞다. ARMv6-M은 워드 경계를 넘어 로드하지
 * 못하므로 워드 안의 위치가 다르면 바이트씩 복사한다. 여기의 변경은 tests/emu/test_string.py로 측정한다. */
static inline __attribute__((always_inline)) void copy_down(unsigned char *d, const unsigned char *s, size_t n)
{
    ptrdiff_t i;

    if (n >= 4 && !unaligned((uintptr_t)d ^ (uintptr_t)s)) {
        while (unaligned((uintptr_t)d + n)) {
            n--;
            d[n] = s[n];
        }
        while (n >= 4) {
            n -= 4;
            *(word_t *)(void *)(d + n) = *(const word_t *)(const void *)(s + n);
        }
    }
    for (i = (ptrdiff_t)n; --i >= 0; )
        d[i] = s[i];
}

void *memcpy(void *restrict d, const void *restrict s, size_t n)
{
    copy_down(d, s, n);
    return d;
}
KW_EXPORT(libc, memcpy);

void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *p = d;
    const unsigned char *q = s;
    ptrdiff_t i;
    void *keep;

    if ((uintptr_t)q - (uintptr_t)p >= n) {     /* s is below d, or they do not overlap / s가 d보다 낮거나 겹치지 않는다. */
        copy_down(p, q, n);
        return d;
    }
    PUT_ASIDE(keep, d);
    if (n >= 4 && !unaligned((uintptr_t)p | (uintptr_t)q))
        do {
            *(word_t *)(void *)p = *(const word_t *)(const void *)q;
            p += 4;
            q += 4;
            n -= 4;
        } while (n >= 4);
    for (i = (ptrdiff_t)n; --i >= 0; )
        *p++ = *q++;
    TAKE_BACK(d, keep);
    return d;
}
KW_EXPORT(libc, memmove);

void *memset(void *d, int c, size_t n)
{
    unsigned char *p = d;
    ptrdiff_t i;

    if (n >= 4) {
        while (unaligned((uintptr_t)p + n)) {
            n--;
            p[n] = (unsigned char)c;
        }
        c = (unsigned char)c;
        c |= c << 8;
        c |= (int)((uint32_t)c << 16);
        while (n >= 4) {
            n -= 4;
            *(word_t *)(void *)(p + n) = (uint32_t)c;
        }
    }
    for (i = (ptrdiff_t)n; --i >= 0; )
        p[i] = (unsigned char)c;
    return d;
}
KW_EXPORT(libc, memset);

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *p = a, *q = b;

    for (; n; n--, p++, q++)
        if (*p != *q)
            return *p - *q;
    return 0;
}
KW_EXPORT(libc, memcmp);

void *memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = s;

    for (; n; n--, p++)
        if (*p == (unsigned char)c)
            return (void *)(size_t)p;
    return NULL;
}
KW_EXPORT(libc, memchr);

size_t strlen(const char *s)
{
    const char *p = s;

    while (*p)
        p++;
    return (size_t)(p - s);
}
KW_EXPORT(libc, strlen);

size_t strnlen(const char *s, size_t n)
{
    size_t i = 0;

    while (i < n && s[i])
        i++;
    return i;
}
KW_EXPORT(libc, strnlen);

int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        unsigned char x = (unsigned char)*a, y = (unsigned char)*b;

        if (x != y || !x)
            return x - y;
    }
    return 0;
}
KW_EXPORT(libc, strncmp);

int strcmp(const char *a, const char *b)
{
    return strncmp(a, b, (size_t)-1);
}
KW_EXPORT(libc, strcmp);

char *strcpy(char *restrict d, const char *restrict s)
{
    char *p = d;

    while ((*p++ = *s++) != 0) { }
    return d;
}
KW_EXPORT(libc, strcpy);

char *strncpy(char *restrict d, const char *restrict s, size_t n)
{
    char *p = d;

    for (; n && *s; n--)
        *p++ = *s++;
    while (n--)
        *p++ = 0;
    return d;
}
KW_EXPORT(libc, strncpy);

char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c)
            return (char *)(size_t)s;
        if (!*s)
            return NULL;
    }
}
KW_EXPORT(libc, strchr);

char *strrchr(const char *s, int c)
{
    const char *found = NULL;

    do {
        if (*s == (char)c)
            found = s;
    } while (*s++);
    return (char *)(size_t)found;
}
KW_EXPORT(libc, strrchr);

/* Length of the start of s in which strchr(set, character) finds something exactly when want is 1.
 * s의 시작부터 strchr(set, character)이 문자를 찾는지 여부가 want가 1인지와 일치하는 구간의 길이다. */
static size_t span(const char *s, const char *set, int want)
{
    const char *p = s;

    for (; *p; p++)
        if ((strchr(set, *p) != NULL) != want)
            break;
    return (size_t)(p - s);
}

size_t strspn(const char *s, const char *set)
{
    return span(s, set, 1);
}

size_t strcspn(const char *s, const char *set)
{
    return span(s, set, 0);
}

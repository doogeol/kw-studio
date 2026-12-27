/* Structures by value and by pointer, unaligned access through memcpy(), byte and halfword arrays, copies of every size.
 * 값과 포인터로 전달하는 구조체, memcpy()를 통한 비정렬 접근, 바이트와 하프워드 배열, 모든 크기의 복사를 다룬다. */
#include "out.h"
#include <string.h>

struct small { uint8_t a; int16_t b; };
struct big { uint64_t d; uint32_t v[7]; struct small s[3]; int8_t tail; };

static NOINLINE struct big change(struct big b, struct small s, uint32_t x)
{
    b.d += x;
    b.v[x % 7] ^= (uint32_t)s.b;
    b.s[x % 3] = s;
    b.s[1].b = (int16_t)(b.s[1].b + s.a);
    b.tail = (int8_t)(b.tail - (int8_t)x);
    return b;
}

static NOINLINE struct small pack(uint32_t x)
{
    return (struct small){(uint8_t)(x >> 3), (int16_t)(x >> 11)};
}

static NOINLINE uint32_t get32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static NOINLINE uint64_t get64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static NOINLINE int16_t get16(const uint8_t *p) { int16_t v; memcpy(&v, p, 2); return v; }
static NOINLINE void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static NOINLINE void put16(uint8_t *p, uint16_t v) { memcpy(p, &v, 2); }
static NOINLINE void put64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }

int test_main(void)
{
    static uint8_t bytes[256];
    static int8_t narrow[64];
    static int16_t half[64];
    struct big b = {0};
    uint32_t h = 1, s = 31337;
    for (int i = 0; i < (QUICK ? 50 : 300); i++) {
        uint32_t x = rnd(&s);
        b = change(b, pack(x), x >> 7);
        put32(bytes + x % 200, x);
        put16(bytes + x / 256 % 200, (uint16_t)(x >> 5));
        put64(bytes + x / 65536 % 200, (uint64_t)x * x);
        h = mix(h, get32(bytes + i % 250));
        h = mix(h, (uint32_t)get16(bytes + i * 7 % 250));
        h = mix64(h, get64(bytes + i * 3 % 240));
        narrow[i % 64] = (int8_t)(narrow[(i + 5) % 64] + x);
        half[i % 64] = (int16_t)(half[(i + 9) % 64] * narrow[i % 64] + 1);
        h = mix(h, (uint32_t)(half[x % 64] - narrow[x % 61]));
        memmove(bytes + x % 100, bytes + x / 128 % 100, x / 4096 % 90);
    }
    h = mix64(h, b.d);
    for (int i = 0; i < 7; i++)
        h = mix(h, b.v[i]);
    for (int i = 0; i < 3; i++)
        h = mix(mix(h, b.s[i].a), (uint32_t)b.s[i].b);
    out_kv("memory", mix(h, (uint32_t)b.tail));
    for (int i = 0; i < 256; i++)
        h = mix(h, bytes[i]);
    out_kv("bytes", h);
    return 0;
}

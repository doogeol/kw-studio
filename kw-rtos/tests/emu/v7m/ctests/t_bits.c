/* Bit fields, bit counting, rotation, byte order, saturation: what a compiler maps to UBFX, SBFX, BFI, CLZ, RBIT, REV, SSAT.
 * 비트 필드, 비트 수 계산, 회전, 바이트 순서, 포화 연산을 컴파일러가 UBFX, SBFX, BFI, CLZ, RBIT, REV, SSAT로 변환한다. */
#include "out.h"

struct packed_bits {
    uint32_t a : 1, b : 5, c : 11, d : 15;
    int32_t e : 3, f : 9, g : 20;
    uint64_t h : 33, i : 31;
};

static NOINLINE uint32_t fields(struct packed_bits *p, uint32_t x)
{
    p->a ^= x;
    p->b += x >> 3;
    p->c = p->c * 3u + p->b;
    p->d = x >> 17;
    p->e = (int32_t)x >> 5;
    p->f -= p->e;
    p->g = p->f * p->e + (int32_t)(x >> 9);
    p->h += (uint64_t)x << 9;
    p->i ^= p->h >> 2;
    return mix64(mix(mix(mix(p->a, p->b), p->c + p->d), (uint32_t)(p->e + p->f + p->g)), (uint64_t)p->h ^ p->i);
}

static NOINLINE uint32_t reverse(uint32_t v)
{
    v = (v >> 1 & 0x55555555u) | (v & 0x55555555u) << 1;
    v = (v >> 2 & 0x33333333u) | (v & 0x33333333u) << 2;
    v = (v >> 4 & 0x0F0F0F0Fu) | (v & 0x0F0F0F0Fu) << 4;
    return __builtin_bswap32(v);
}

static NOINLINE int32_t clamp(int32_t v, int32_t low, int32_t high)
{
    return v < low ? low : v > high ? high : v;
}

#define ROTATE(x, n) ((x) >> (n) | (x) << (32 - (n)))

int test_main(void)
{
    struct packed_bits p = {0};
    uint32_t h = 0, s = 0x1234567;
    for (int i = 0; i < (QUICK ? 60 : 400); i++) {
        uint32_t x = rnd(&s), y = i % 9 ? x : 1u << (i & 31);
        h = mix(h, fields(&p, x));
        h = mix(h, reverse(y));
        h = mix(h, (uint32_t)__builtin_clz(y | 1) + ((uint32_t)__builtin_ctz(y | 0x80000000u) << 8));
        h = mix64(h, (uint64_t)__builtin_clzll((uint64_t)x << (i & 31) | 1));
        h = mix(h, (uint32_t)__builtin_popcount(x) + __builtin_parity(y));
        h = mix(h, __builtin_bswap16((uint16_t)x) + (uint32_t)(int16_t)__builtin_bswap16((uint16_t)(x >> 7)));
        h = mix(h, (uint32_t)clamp((int32_t)x >> (i & 15), -128, 127));
        h = mix(h, (uint32_t)clamp((int32_t)x >> (i & 15), 0, 255));
        h = mix(h, (uint32_t)clamp((int32_t)x, -32768, 32767));
        h = mix(h, ROTATE(x, 13) ^ ROTATE(y, 5) ^ (x & 0xFF00FF00u) ^ (y | 0x00AB00ABu));
        h = mix(h, (x & ~0xFF0u) | (y & 0xFFu) << 4);
        if (i % 50 == 0)
            out_kv("bits", h);
    }
    out_kv("bits", h);
    return (int)(h & 0x7F);
}

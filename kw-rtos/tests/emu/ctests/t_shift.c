/* Shifts and bit manipulation with run-time amounts: 32-bit shifts by 0..31, 64-bit shifts by 0..63
 * (libgcc helpers on Cortex-M0), rotates, sign extension, bit counting, reversal and byte swaps.
 * 이동량을 실행 중에 정하는 시프트와 비트 조작이다. 32비트는 0~31, 64비트는 0~63만큼 이동한다(Cortex-M0에서는 libgcc 도우미
 * 사용). 회전, 부호 확장, 비트 수 계산, 순서 뒤집기, 바이트 교환도 검사한다. */
#include "out.h"

static const uint32_t pattern[] = {
    0x00000000, 0x00000001, 0x80000000, 0x80000001, 0xFFFFFFFF, 0x7FFFFFFF, 0x12345678, 0xDEADBEEF,
    0x0000FFFF, 0xFFFF0000, 0x00FF00FF, 0xA5A5A5A5,
};
#define NPAT ((int)(sizeof(pattern) / sizeof(pattern[0])))

static NOINLINE uint32_t lsl32(uint32_t x, unsigned n) { return x << n; }
static NOINLINE uint32_t lsr32(uint32_t x, unsigned n) { return x >> n; }
static NOINLINE int32_t asr32(int32_t x, unsigned n) { return x >> n; }
static NOINLINE uint32_t ror32(uint32_t x, unsigned n) { return (x >> n) | (x << ((32 - n) & 31)); }
static NOINLINE uint32_t rol32(uint32_t x, unsigned n) { return (x << n) | (x >> ((32 - n) & 31)); }
static NOINLINE uint64_t lsl64(uint64_t x, unsigned n) { return x << n; }
static NOINLINE uint64_t lsr64(uint64_t x, unsigned n) { return x >> n; }
static NOINLINE int64_t asr64(int64_t x, unsigned n) { return x >> n; }
static NOINLINE uint64_t ror64(uint64_t x, unsigned n) { return (x >> n) | (x << ((64 - n) & 63)); }
static NOINLINE uint16_t lsl16(uint16_t x, unsigned n) { return (uint16_t)(x << n); }
static NOINLINE int16_t asr16(int16_t x, unsigned n) { return (int16_t)(x >> n); }
static NOINLINE uint8_t lsr8(uint8_t x, unsigned n) { return (uint8_t)(x >> n); }
static NOINLINE int8_t asr8(int8_t x, unsigned n) { return (int8_t)(x >> n); }

static NOINLINE int32_t sign_extend(uint32_t x, unsigned width)     /* width = 1..32 / 폭은 1~32다. */
{
    return (int32_t)(x << (32 - width)) >> (32 - width);
}

static NOINLINE unsigned popcount_loop(uint32_t x)
{
    unsigned n = 0;
    for (; x; x &= x - 1)
        n++;
    return n;
}

static NOINLINE unsigned popcount_swar(uint32_t x)
{
    x = x - ((x >> 1) & 0x55555555);
    x = (x & 0x33333333) + ((x >> 2) & 0x33333333);
    x = (x + (x >> 4)) & 0x0F0F0F0F;
    return (x * 0x01010101) >> 24;
}

static NOINLINE unsigned clz_loop(uint32_t x)
{
    unsigned n = 0;
    if (!x)
        return 32;
    while (!(x & 0x80000000)) {
        x <<= 1;
        n++;
    }
    return n;
}

static NOINLINE unsigned ctz_loop(uint32_t x)
{
    unsigned n = 0;
    if (!x)
        return 32;
    while (!(x & 1)) {
        x >>= 1;
        n++;
    }
    return n;
}

static NOINLINE uint32_t bit_reverse(uint32_t x)
{
    x = (x >> 1 & 0x55555555) | (x & 0x55555555) << 1;
    x = (x >> 2 & 0x33333333) | (x & 0x33333333) << 2;
    x = (x >> 4 & 0x0F0F0F0F) | (x & 0x0F0F0F0F) << 4;
    return __builtin_bswap32(x);
}

static NOINLINE uint32_t field_insert(uint32_t word, uint32_t value, unsigned pos, unsigned width)
{
    uint32_t mask = (width == 32 ? 0xFFFFFFFF : (1u << width) - 1) << pos;
    return (word & ~mask) | ((value << pos) & mask);
}

int test_main(void)
{
    uint32_t h32 = 1, h64 = 2, hrot = 3, hsmall = 4, hsx = 5, hcnt = 6, hrev = 7, hfld = 8;
    for (int i = 0; i < NPAT; i++) {
        uint32_t x = opaque(pattern[i]);
        uint64_t x64 = (uint64_t)x << 32 | opaque(pattern[(i + 5) % NPAT]);
        for (unsigned n = 0; n < 32; n++) {
            h32 = mix(h32, lsl32(x, n));
            h32 = mix(h32, lsr32(x, n));
            h32 = mix(h32, (uint32_t)asr32((int32_t)x, n));
            hrot = mix(hrot, ror32(x, n));
            hrot = mix(hrot, rol32(x, n));
            hsx = mix(hsx, (uint32_t)sign_extend(x, n + 1));
            hfld = mix(hfld, field_insert(x, 0xFFFFFFFF, n, 32 - n));
            hfld = mix(hfld, field_insert(~x, 0, n & 15, (n & 15) + 1));
        }
        for (unsigned n = 0; n < 64; n++) {
            h64 = mix64(h64, lsl64(x64, n));
            h64 = mix64(h64, lsr64(x64, n));
            h64 = mix64(h64, (uint64_t)asr64((int64_t)x64, n));
            hrot = mix64(hrot, ror64(x64, n));
        }
        for (unsigned n = 0; n < 16; n++) {
            hsmall = mix(hsmall, lsl16((uint16_t)x, n));
            hsmall = mix(hsmall, (uint32_t)asr16((int16_t)(x >> 8), n));
            hsmall = mix(hsmall, lsr8((uint8_t)(x >> 24), n & 7));
            hsmall = mix(hsmall, (uint32_t)asr8((int8_t)(x >> 5), n & 7));
        }
        hcnt = mix(hcnt, popcount_loop(x));
        hcnt = mix(hcnt, popcount_swar(x));
        hcnt = mix(hcnt, clz_loop(x));
        hcnt = mix(hcnt, ctz_loop(x));
        hcnt = mix(hcnt, (unsigned)__builtin_clz(x | 1));
        hcnt = mix(hcnt, (unsigned)__builtin_ctz(x | 0x80000000));
        hcnt = mix(hcnt, (unsigned)__builtin_popcount(x));
        hcnt = mix(hcnt, (unsigned)__builtin_clzll(x64 | 1));
        hrev = mix(hrev, bit_reverse(x));
        hrev = mix(hrev, __builtin_bswap32(x));
        hrev = mix(hrev, __builtin_bswap16((uint16_t)x));
        hrev = mix64(hrev, __builtin_bswap64(x64));
    }
    out_kv("shift32", h32);
    out_kv("shift64", h64);
    out_kv("rotate", hrot);
    out_kv("small", hsmall);
    out_kv("signext", hsx);
    out_kv("count", hcnt);
    out_kv("reverse", hrev);
    out_kv("field", hfld);
    out_kv("clz(1)", clz_loop(opaque(1)));
    out_kv("ror(0x80000001,1)", ror32(opaque(0x80000001), 1));
    out_kv64("asr64(min,63)", (uint64_t)asr64((int64_t)opaque64(0x8000000000000000), 63));
    return 0;
}

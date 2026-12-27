/* 64-bit arithmetic, long multiplication, division of every width and sign.
 * 64비트 산술, 긴 곱셈, 모든 비트 폭과 부호의 나눗셈을 다룬다. */
#include "out.h"

static NOINLINE uint64_t multiply(uint64_t a, uint64_t b) { return a * b; }
static NOINLINE int64_t accumulate(int64_t sum, int32_t a, int32_t b) { return sum + (int64_t)a * b; }
static NOINLINE uint64_t accumulate_u(uint64_t sum, uint32_t a, uint32_t b) { return sum + (uint64_t)a * b; }
static NOINLINE uint32_t upper(uint32_t a, uint32_t b) { return (uint32_t)((uint64_t)a * b >> 32); }
static NOINLINE uint32_t remainder_of(uint32_t a, uint32_t b) { return a % b; }
static NOINLINE int32_t quotient(int32_t a, int32_t b) { return a / b; }

static const uint32_t corner[] = {0, 1, 2, 3, 7, 10, 0x7FFF, 0x8000, 0xFFFF, 0x10000, 0x7FFFFFFF, 0x80000000u, 0x80000001u, 0xFFFFFFFEu, 0xFFFFFFFFu};
#define CORNERS (sizeof corner / sizeof corner[0])

int test_main(void)
{
    uint32_t h = 0, s = 99;
    int64_t sum = 0;
    uint64_t sum_u = 0;
    for (size_t i = 0; i < CORNERS; i++)
        for (size_t j = 0; j < CORNERS; j++) {
            uint32_t a = corner[i], b = corner[j];
            sum = accumulate(sum, (int32_t)a, (int32_t)b);
            sum_u = accumulate_u(sum_u, a, b);
            h = mix(mix64(mix64(h, (uint64_t)sum), sum_u), upper(a, b));
            if (b)
                h = mix(mix(h, a / b), remainder_of(a, b));
            if (b && !(a == 0x80000000u && b == 0xFFFFFFFFu))
                h = mix(mix(h, (uint32_t)quotient((int32_t)a, (int32_t)b)), (uint32_t)((int32_t)a % (int32_t)b));
            h = mix(h, (uint32_t)((int32_t)a / 10 + (int32_t)b % 7) + a / 1000 + b % 1000);
        }
    out_kv("corners", h);
    for (int i = 0; i < (QUICK ? 40 : 300); i++) {
        uint64_t a = (uint64_t)rnd(&s) << 32 | rnd(&s), b = ((uint64_t)rnd(&s) << 32 | rnd(&s)) >> (i % 63);
        unsigned n = i % 64;
        h = mix64(h, multiply(a, b));
        h = mix64(h, a / (b | 1));
        h = mix64(h, (uint64_t)((int64_t)a / (int64_t)(b >> 1 | 1)));
        h = mix64(h, a % (b >> 33 | 1));
        h = mix64(h, a << n | a >> (64 - n) % 64);
        h = mix64(h, (uint64_t)((int64_t)a >> n) + (a - b) + (a < b));
        h = mix(h, (uint32_t)((int64_t)a < (int64_t)b) + 2 * (a > b) + 4 * ((int64_t)a >= (int64_t)(b << 1)));
    }
    out_kv("random", h);
    return (int)(h >> 25);
}

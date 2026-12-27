/* Division, modulo and 64-bit arithmetic.  On Cortex-M0 all of it goes through libgcc:
 * __aeabi_uidiv, __aeabi_idiv, __aeabi_uidivmod, __aeabi_lmul, __aeabi_uldivmod, __aeabi_ldivmod.
 * 나눗셈, 나머지, 64비트 연산이다. Cortex-M0에서는 모두 libgcc의 __aeabi_uidiv, __aeabi_idiv, __aeabi_uidivmod, __aeabi_lmul,
 * __aeabi_uldivmod, __aeabi_ldivmod를 거친다. */
#include "out.h"

static const uint64_t edge[] = {
    0, 1, 2, 3, 5, 7, 10, 16, 0xFF, 0x100, 1000, 0xFFFF, 0x10000, 1000000, 0x7FFFFFFF, 0x80000000,
    0xFFFFFFFF, 0x100000000, 0x100000001, 0x7FFFFFFFFFFFFFFF, 0x8000000000000000, 0xFFFFFFFFFFFFFFFF,
    0x123456789ABCDEF0, 1000000007, 0xFFFFFFFF00000000, 0x00000001FFFFFFFF,
};
#define NEDGE ((int)(sizeof(edge) / sizeof(edge[0])))
#define NRAND (QUICK ? 60 : 400)

static NOINLINE uint32_t udiv32(uint32_t a, uint32_t b) { return a / b; }
static NOINLINE uint32_t umod32(uint32_t a, uint32_t b) { return a % b; }
static NOINLINE int32_t sdiv32(int32_t a, int32_t b) { return a / b; }
static NOINLINE int32_t smod32(int32_t a, int32_t b) { return a % b; }
static NOINLINE uint64_t mul64(uint64_t a, uint64_t b) { return a * b; }
static NOINLINE uint64_t udiv64(uint64_t a, uint64_t b) { return a / b; }
static NOINLINE uint64_t umod64(uint64_t a, uint64_t b) { return a % b; }
static NOINLINE int64_t sdiv64(int64_t a, int64_t b) { return a / b; }
static NOINLINE int64_t smod64(int64_t a, int64_t b) { return a % b; }
static NOINLINE uint64_t widen(uint32_t a, uint32_t b) { return (uint64_t)a * b; }
static NOINLINE int64_t swiden(int32_t a, int32_t b) { return (int64_t)a * b; }
static NOINLINE uint32_t div10(uint32_t a) { return a / 10; }
static NOINLINE uint32_t mod7(uint32_t a) { return a % 7; }
static NOINLINE int32_t sdiv3(int32_t a) { return a / 3; }
static NOINLINE int32_t sdiv_pow2(int32_t a) { return a / 16; }
static NOINLINE int cmp64(int64_t a, int64_t b) { return a < b ? -1 : a > b; }
static NOINLINE int ucmp64(uint64_t a, uint64_t b) { return a < b ? -1 : a > b; }

static uint32_t h32, h64, hconst;

static void try32(uint32_t a, uint32_t b)
{
    if (b) {
        h32 = mix(h32, udiv32(a, b));
        h32 = mix(h32, umod32(a, b));
    }
    if (b && !(a == 0x80000000 && b == 0xFFFFFFFF)) {
        h32 = mix(h32, (uint32_t)sdiv32((int32_t)a, (int32_t)b));
        h32 = mix(h32, (uint32_t)smod32((int32_t)a, (int32_t)b));
    }
    hconst = mix(hconst, div10(a));
    hconst = mix(hconst, mod7(a));
    hconst = mix(hconst, (uint32_t)sdiv3((int32_t)a));
    hconst = mix(hconst, (uint32_t)sdiv_pow2((int32_t)b));
}

static void try64(uint64_t a, uint64_t b)
{
    h64 = mix64(h64, mul64(a, b));
    h64 = mix64(h64, widen((uint32_t)a, (uint32_t)b));
    h64 = mix64(h64, (uint64_t)swiden((int32_t)a, (int32_t)(b >> 7)));
    h64 = mix(h64, (uint32_t)cmp64((int64_t)a, (int64_t)b));
    h64 = mix(h64, (uint32_t)ucmp64(a, b));
    h64 = mix64(h64, a + b);
    h64 = mix64(h64, a - b);
    if (b) {
        h64 = mix64(h64, udiv64(a, b));
        h64 = mix64(h64, umod64(a, b));
    }
    if (b && !(a == 0x8000000000000000 && b == 0xFFFFFFFFFFFFFFFF)) {
        h64 = mix64(h64, (uint64_t)sdiv64((int64_t)a, (int64_t)b));
        h64 = mix64(h64, (uint64_t)smod64((int64_t)a, (int64_t)b));
    }
}

static NOINLINE uint32_t gcd(uint32_t a, uint32_t b)
{
    while (b) {
        uint32_t t = a % b;
        a = b;
        b = t;
    }
    return a;
}

static NOINLINE uint32_t modexp(uint32_t base, uint32_t exp, uint32_t mod)
{
    uint64_t result = 1, b = base % mod;
    for (; exp; exp >>= 1) {
        if (exp & 1)
            result = result * b % mod;
        b = b * b % mod;
    }
    return (uint32_t)result;
}

static NOINLINE uint32_t isqrt64(uint64_t x)
{
    uint64_t root = 0, bit = (uint64_t)1 << 62;
    while (bit > x)
        bit >>= 2;
    for (; bit; bit >>= 2) {
        if (x >= root + bit) {
            x -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
    }
    return (uint32_t)root;
}

static NOINLINE void print_u64(uint64_t v)      /* decimal, by repeated division / 나눗셈을 반복해 10진수로 변환한다. */
{
    char digits[20];
    int n = 0;
    do {
        digits[n++] = (char)('0' + (unsigned)(v % 10));
        v /= 10;
    } while (v);
    while (n)
        out_byte((uint8_t)digits[--n]);
    out_byte('\n');
}

int test_main(void)
{
    uint32_t seed = opaque(0x9E3779B9);
    for (int i = 0; i < NEDGE; i++)
        for (int j = 0; j < NEDGE; j++) {
            uint64_t a = opaque64(edge[i]), b = opaque64(edge[j]);
            try32((uint32_t)a, (uint32_t)b);
            try64(a, b);
        }
    for (int i = 0; i < NRAND; i++) {
        uint64_t a = rnd(&seed);            /* one rnd() per statement: the order must be defined
                                             * 순서를 확정해야 하므로 문장마다 rnd()를 한 번만 호출한다. */
        uint64_t b = rnd(&seed);
        a = a << 32 | rnd(&seed);
        b = b << 32 | rnd(&seed);
        b >>= rnd(&seed) % 60;
        try32((uint32_t)a, (uint32_t)b);
        try64(a, b);
    }
    out_kv("div32", h32);
    out_kv("div64", h64);
    out_kv("divconst", hconst);
    out_kv("gcd", gcd(opaque(1071), 462) + gcd(opaque(0xFFFFFFFF), 0x10001) + gcd(opaque(17), 0));
    out_kv("modexp", modexp(opaque(4), 13, 497) ^ modexp(opaque(0x12345), 0xFFFF, 1000000007));
    out_kv("isqrt", isqrt64(opaque64(0xFFFFFFFFFFFFFFFF)) ^ isqrt64(opaque64(1000000)) << 8);
    print_u64(opaque64(0));
    print_u64(opaque64(0xFFFFFFFFFFFFFFFF));
    print_u64(opaque64(1234567890123456789));
    print_u64(mul64(opaque64(0x100000000), 0x100000001));
    return 0;
}

/* Switches (TBB, TBH, comparisons), recursion, function pointers, conditional execution, varying stack frames.
 * switch(TBB, TBH, 비교), 재귀, 함수 포인터, 조건부 실행, 크기가 달라지는 스택 프레임을 다룬다. */
#include "out.h"

static NOINLINE uint32_t dense(uint32_t n, uint32_t x)
{
    switch (n) {
    case 0: return x + 1;
    case 1: return x * 3;
    case 2: x ^= 0x55; /* fall through */
    case 3: return x - 7;
    case 4: return x >> 3;
    case 5: return ~x;
    case 6: x = opaque(x) * x; break;
    case 7: return x << 5;
    case 9: return x / 3;
    case 10: x += n; break;
    case 11: return -x;
    default: return n;
    }
    return x ^ n;
}

#define FAR(n) case n: h = mix(h, x + n); h = mix(h ^ n, x >> (n & 15)); h = mix(h + n, x * (n | 1)); \
    h = mix(h - n, x ^ (n << 8)); h = mix(h, x - 3 * n); break;

static NOINLINE uint32_t large(uint32_t n, uint32_t x)      /* more code than the bytes of a TBB reach
                                                             * TBB의 바이트 오프셋으로 갈 수 있는 범위보다 코드가 크다. */
{
    uint32_t h = n;
    switch (n) {
    FAR(20) FAR(21) FAR(22) FAR(23) FAR(24) FAR(25) FAR(26) FAR(27) FAR(28) FAR(29) FAR(30) FAR(31)
    }
    return h;
}

static NOINLINE uint32_t sparse(int32_t n)
{
    switch (n) {
    case -1000000: return 1;
    case -5: return 2;
    case 77: return 3;
    case 4096: return 4;
    case 0x7FFFFFFF: return 5;
    }
    return 6;
}

static NOINLINE uint32_t ackermann(uint32_t m, uint32_t n)
{
    return !m ? n + 1 : !n ? ackermann(m - 1, 1) : ackermann(m - 1, ackermann(m, n - 1));
}

static NOINLINE void sort(int32_t *v, int low, int high)
{
    if (low >= high)
        return;
    int32_t pivot = v[(low + high) / 2];
    int i = low, j = high;
    while (i <= j) {
        while (v[i] < pivot) i++;
        while (v[j] > pivot) j--;
        if (i <= j) {
            int32_t t = v[i];
            v[i++] = v[j];
            v[j--] = t;
        }
    }
    sort(v, low, j);
    sort(v, i, high);
}

static NOINLINE unsigned queens(unsigned n, uint32_t columns, uint32_t left, uint32_t right)
{
    unsigned count = 0;
    uint32_t all = (1u << n) - 1;
    if (columns == all)
        return 1;
    for (uint32_t open = all & ~(columns | left | right); open; open &= open - 1) {
        uint32_t bit = open & -open;
        count += queens(n, columns | bit, (left | bit) << 1, (right | bit) >> 1);
    }
    return count;
}

static uint32_t twice(uint32_t v) { return 2 * v; }
static uint32_t square(uint32_t v) { return v * v; }
static uint32_t flip(uint32_t v) { return ~v; }
static uint32_t (*const functions[])(uint32_t) = {twice, square, flip};

int test_main(void)
{
    static int32_t v[200];
    uint32_t h = 0, s = 4711;
    for (uint32_t n = 0; n < 40; n++)
        h = mix(mix(h, dense(opaque(n), rnd(&s))), large(opaque(n), rnd(&s)));
    out_kv("switch", h);
    const int32_t keys[] = {-1000000, -5, 77, 4096, 0x7FFFFFFF, 0, -4, 78};
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++)
        h = mix(h, sparse(keys[i]));
    out_kv("sparse", h);
    h = mix(h, ackermann(2, QUICK ? 4 : 9));
    int count = QUICK ? 60 : 200;
    for (int i = 0; i < count; i++)
        v[i] = (int32_t)rnd(&s) >> (i & 31);
    sort(v, 0, count - 1);
    for (int i = 0; i < count; i++)
        h = mix(h, (uint32_t)v[i]);
    out_kv("sorted", h);
    out_kv("queens", queens(QUICK ? 5 : 7, 0, 0, 0));
    for (int i = 0; i < 30; i++)
        h = functions[(h ^ i) % 3](h) + i;
    out_kv("pointers", h);
    return 0;
}

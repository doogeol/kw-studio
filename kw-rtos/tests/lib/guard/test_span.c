/* The helpers of kw/span.h against the same questions in 64-bit arithmetic, over every triple of the numbers at which 32-bit
 * arithmetic breaks, and over all small ones.
 * 32비트 산술이 깨지는 수들의 모든 세 값 조합과 작은 수의 모든 조합에서 kw/span.h의 도우미를 같은 판정을 하는 64비트 연산과
 * 비교한다. */
#include <kw/span.h>
#include "kw_sweep.h"

KW_SWEEP_MAIN

static uint32_t checks, failures;
static void check(int ok, const char *what, uint32_t a, uint32_t b, uint32_t c)
{
    checks++;
    if (!ok && ++failures < 20u)
        printf("FAIL %s: 0x%x 0x%x 0x%x\n", what, a, b, c);
}

static void two(uint32_t a, uint32_t b)
{
    uint64_t sum = (uint64_t)a + b, product = (uint64_t)a * b;
    uint32_t out = 0;
    int ok = kw_span_add(a, b, &out);

    check(ok == (sum <= 0xFFFFFFFFu) && out == (uint32_t)sum, "kw_span_add", a, b, 0);
    ok = kw_span_mul(a, b, &out);
    check(ok == (product <= 0xFFFFFFFFu) && out == (uint32_t)product, "kw_span_mul", a, b, 0);
}

static void three(uint32_t start, uint32_t count, uint32_t limit)
{
    check(kw_span_ok(start, count, limit) == kw_sweep_in(start, count, limit), "kw_span_ok", start, count, limit);
}

/* Ranges that have passed kw_span_ok(): the last unit of one against the first of the other, one by one.
 * kw_span_ok()를 통과한 범위에서 한쪽의 마지막 단위와 다른 쪽의 첫 단위를 하나씩 대조한다. */
static void test_meets(void)
{
    uint32_t a, an, b, bn, i, meet;

    for (a = 0; a < 9u; a++)
        for (an = 0; an < 9u - a; an++)
            for (b = 0; b < 9u; b++)
                for (bn = 0; bn < 9u - b; bn++) {
                    for (meet = 0, i = a; i < a + an; i++)
                        meet |= i >= b && i < b + bn;
                    check(kw_span_meets(a, an, b, bn) == (int)meet, "kw_span_meets", a << 8 | an, b << 8 | bn, meet);
                }
    check(kw_span_meets(0xFFFFFFF0u, 15, 0xFFFFFFFEu, 1) && !kw_span_meets(0xFFFFFFF0u, 14, 0xFFFFFFFEu, 1), "kw_span_meets", 0, 0, 0);
}

static void test_mem(void)
{
    const uintptr_t end = UINTPTR_MAX;
    uint8_t here[4];

    check(!kw_span_mem(NULL, 0) && !kw_span_mem(NULL, 4), "kw_span_mem: NULL", 0, 0, 0);
    check(kw_span_mem(here, 4) && kw_span_mem(here, 0), "kw_span_mem: a buffer", 0, 0, 0);
    check(kw_span_mem((const void *)(end - 16u), 16) && !kw_span_mem((const void *)(end - 16u), 17) &&
          !kw_span_mem((const void *)(end - 16u), 0xFFFFFFFFu), "kw_span_mem: the end of the address space", 0, 0, 0);
}

static void test_seal(void)
{
    struct kw_seal s = { 0 };
    uint32_t i;

    check(kw_seal_ok(&s) == (KW_CFG_STORAGE_GUARD < 2), "kw_seal_ok: never set", 0, 0, 0);
    kw_seal_set(&s, 0);
    check(kw_seal_ok(&s) && s.v == 0u, "kw_seal_set: 0", 0, 0, 0);
    kw_seal_set(&s, 0x00100000u);
    check(kw_seal_ok(&s) && s.v == 0x00100000u, "kw_seal_set", 0, 0, 0);
#if KW_CFG_STORAGE_GUARD > 1
    for (i = 0; i < 32u; i++) {
        struct kw_seal t = s;

        t.v ^= 1u << i;
        check(!kw_seal_ok(&t), "kw_seal_ok: a bit of the limit", i, 0, 0);
        t = s;
        t.n ^= 1u << i;
        check(!kw_seal_ok(&t), "kw_seal_ok: a bit of the copy", i, 0, 0);
    }
    s.v = s.n = 0xFFFFFFFFu;                                /* memory that somebody has filled / 이미 누군가 채워 둔 메모리 */
    check(!kw_seal_ok(&s), "kw_seal_ok: all ones", 0, 0, 0);
#else
    (void)i;
#endif
}

int main(void)
{
    static struct kw_sweep_set b;
    uint32_t i, j, k;

    kw_sweep_edges(&b, 0x100000u, 512u);
    kw_sweep_wraps(&b, 512u);
    kw_sweep_wraps(&b, 4096u);
    for (i = 0; i < b.n; i++)
        for (j = 0; j < b.n; j++) {
            two(b.v[i], b.v[j]);
            for (k = 0; k < b.n; k++)
                three(b.v[i], b.v[j], b.v[k]);
        }
    for (i = 0; i < 18u; i++)
        for (j = 0; j < 18u; j++)
            for (k = 0; k < 18u; k++)
                three(i, j, k);
    test_meets();
    test_mem();
    test_seal();
    printf("%d cores, %u checks, %u failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0u;
}

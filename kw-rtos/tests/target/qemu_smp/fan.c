/* Vary the destination mailbox only. CPU 0 issues 15 valid wake tokens each
 * round. The 15 sleepers always run on CPUs 1..15. Collected in ABBA order.
 * 수신 스레드는 그대로 두고 CPU 7의 메일박스 하나로 모을 때와 각 실행 코어로 보낼 때를 비교한다. */
#include "../kernel/test_image.h"
#include <kw/kw_ipi.h>
#define MUST(c) do { if (!(c)) finish(__LINE__); } while (0)
#define BLOCK 64u
#define SINK 7u
static kw_thread_t control, worker[16];
static uint32_t main_stack[320], stacks[16][176], completed[16];
static kw_ipi_token_t token[16];
KW_USED uint32_t times[4 * BLOCK], unblocked[4], signals[4], full, stale, total;
KW_USED uint32_t expired;
FATAL_ENDS_THE_RUN

static void sleeper(void *arg)
{
    uint32_t cpu = (uint32_t)(uintptr_t)arg;
    for (uint32_t i = 0; i < 4 * BLOCK; ++i) {
        int rc = kw_ipi_sleep(KW_MS(1000));
        if (rc == KW_ETIMEOUT)
            (void)kw_atomic_inc(&expired);
        MUST(rc == KW_OK);
        MUST(kw_core_id() == cpu);
        kw_arch_store(&completed[cpu], i + 1);
    }
}

static void counts(uint32_t *irq, uint32_t *good)
{
    kw_ipi_stats_t s;
    *irq = *good = 0;
    full = stale = total = 0;
    for (uint32_t cpu = 0; cpu < 16; ++cpu) {
        MUST(kw_ipi_get_stats(cpu, &s) == KW_OK && !s.depth);
        *irq += s.assertions;
        *good += s.delivered;
        full += s.full;
        stale += s.stale;
        total += s.wakes;
    }
}

static void run(void *arg)
{
    uint32_t c, a, b, x, y;
    (void)arg;
    while (kw_cores_online() != 0xFFFFu)
        kw_arch_cpu_relax();
    kw_thread_sleep(6);
    counts(&a, &b);
    for (uint32_t k = 0; k < 4; ++k) {
        int direct = k == 1 || k == 2;
        for (uint32_t i = k * BLOCK; i < (k + 1) * BLOCK; ++i) {
            for (c = 1; c < 16; ++c) {
                int r;
                while ((r = kw_ipi_token_get(&worker[c], &token[c])) == KW_EAGAIN)
                    kw_arch_cpu_relax();
                MUST(r == KW_OK);
            }
            uint32_t t = (uint32_t)kw_time_us();
            for (c = 1; c < 16; ++c)
                MUST(kw_ipi_wake(direct ? c : SINK, token[c]) == KW_OK);
            for (c = 1; c < 16; ++c)
                while (kw_arch_load(&completed[c]) != i + 1)
                    kw_arch_cpu_relax();
            times[i] = (uint32_t)kw_time_us() - t;
        }
        kw_thread_sleep(3);
        counts(&x, &y);
        signals[k] = x - a;
        unblocked[k] = y - b;
        a = x;
        b = y;
    }
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    for (uint32_t c = 1; c < 16; ++c)
        MUST(kw_thread_create(&worker[c], "wait", sleeper, (void *)(uintptr_t)c,
                              stacks[c], sizeof stacks[c], 2, KW_CORE(c)) == KW_OK);
    MUST(kw_thread_create(&control, "fan", run, NULL, main_stack, sizeof main_stack, 2, KW_CORE(0)) == KW_OK);
    MUST(kw_arch_start_secondaries() == 0xFFFFu);
    kw_kernel_start();
    return 0;
}

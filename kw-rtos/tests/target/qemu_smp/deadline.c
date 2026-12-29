/* No mailbox writes outside kw_ipi_wake. CPU 7 briefly masks local IRQs while
 * CPU 0 issues a burst. Only the fifth waiter in a burst has a 1-tick limit.
 * CPU 7에서 잠시 IRQ를 막은 동안 CPU 0이 여러 건을 보낸다. 다섯 번째 대기만 기한이 1틱이다.
 * 매 묶음 사이에 큐가 비므로 앞선 과부하 이력을 이어받아서는 안 된다. */
#include "../kernel/test_image.h"
#include <kw/kw_ipi.h>
#define MUST(c) do { if (!(c)) finish(__LINE__); } while (0)
#define RX 7u
static kw_thread_t control, worker[5], gate;
static uint32_t main_stack[256], stacks[5][192], gate_stack[160];
static uint32_t ready, go, session, start_us;
KW_USED uint32_t before[5], expired[5], mask_us[5], age_us[5], delivered, stale, submitted;
FATAL_ENDS_THE_RUN

static void hold_local(void *arg)
{
    (void)arg;
    kw_key_t k = kw_arch_irq_save();
    uint32_t start = (uint32_t)kw_time_us();
    kw_arch_store(&ready, 1);
    while (!kw_arch_load(&go))
        kw_arch_cpu_relax();
    mask_us[session] = (uint32_t)kw_time_us() - start;
    kw_arch_irq_restore(k);
}

static void waiter(void *arg)
{
    uint32_t timed = (uint32_t)(uintptr_t)arg;
    if (timed)
        start_us = (uint32_t)kw_time_us();
    int r = kw_ipi_sleep(timed ? 1u : KW_FOREVER);
    if (timed) {
        MUST(r == KW_OK || r == KW_ETIMEOUT);
        expired[session] = (r == KW_ETIMEOUT);
    } else MUST(r == KW_OK);
}

static void arm(uint32_t j, kw_ipi_token_t *tok)
{
    int r;
    MUST(kw_thread_create(&worker[j], "w", waiter, (void *)(uintptr_t)(j == 4), stacks[j],
                          sizeof stacks[j], 2, KW_CORE(RX)) == KW_OK);
    while ((r = kw_ipi_token_get(&worker[j], tok)) == KW_EAGAIN)
        kw_arch_cpu_relax();
    MUST(r == KW_OK);
}

static void run(void *arg)
{
    const uint32_t shape[5] = {5,4,4,4,5};
    kw_ipi_token_t tok[5];
    kw_ipi_stats_t s;
    uint32_t i, j, n, total = 0;
    (void)arg;
    while (kw_cores_online() != 0xFFFFu)
        kw_arch_cpu_relax();
    for (i = 0; i < 5; ++i) {
        session = i;
        n = shape[i];
        for (j = 0; j < 4; ++j)
            arm(j, &tok[j]);
        kw_thread_sleep(6);
        MUST(kw_ipi_get_stats(RX, &s) == KW_OK && !s.depth);
        kw_key_t k = kw_lock();
        before[i] = kw_cpus[RX].ipi_batches;
        kw_unlock(k);
        if (n == 5)
            arm(4, &tok[4]);
        kw_arch_store(&go, 0);
        kw_arch_store(&ready, 0);
        MUST(kw_thread_create(&gate, "hold", hold_local, NULL, gate_stack, sizeof gate_stack,
                              3, KW_CORE(RX)) == KW_OK);
        while (!kw_arch_load(&ready))
            kw_arch_cpu_relax();
        for (j = 0; j < n; ++j)
            MUST(kw_ipi_wake(RX, tok[j]) == KW_OK);
        if (n == 5)
            age_us[i] = (uint32_t)kw_time_us() - start_us;
        kw_arch_store(&go, 1);
        MUST(kw_thread_join(&gate, KW_FOREVER) == KW_OK);
        for (j = 0; j < n; ++j)
            MUST(kw_thread_join(&worker[j], KW_FOREVER) == KW_OK);
        total += n;
        do {
            MUST(kw_ipi_get_stats(RX, &s) == KW_OK);
        } while (s.depth || s.delivered + s.stale < total);
    }
    submitted = s.wakes;
    delivered = s.delivered;
    stale = s.stale;
    MUST(submitted == total && delivered + stale == total);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_thread_create(&control, "measure", run, NULL, main_stack, sizeof main_stack,
                          1, KW_CORE(0)) == KW_OK);
    MUST(kw_arch_start_secondaries() == 0xFFFFu);
    kw_kernel_start();
    return 0;
}

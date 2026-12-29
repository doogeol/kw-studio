/* Fifteen producers cannot stop until an ordinary thread on the saturated CPU makes progress.
 * 수신 코어의 일반 스레드가 실행돼야 송신 코어 15개가 전송을 멈춘다. */
#include "../kernel/test_image.h"
#include <kw/kw_ipi.h>

#define MUST(c) do { if (!(c)) finish(__LINE__); } while (0)

static kw_thread_t worker[16];
static uint32_t stacks[16][160], sent[16];
static kw_atomic_t ready, stop;
static kw_sem_t done;
KW_USED uint32_t progress, accepted, stale, full;

FATAL_ENDS_THE_RUN

static void flood(void *arg)
{
    uint32_t cpu = (uint32_t)(uintptr_t)arg;
    kw_ipi_token_t unused = { 0, 1 };

    (void)kw_atomic_inc(&ready);
    while (kw_atomic_get(&ready) != 16u)
        kw_arch_cpu_relax();
    while (!kw_atomic_get(&stop)) {
        int r = kw_ipi_wake(0, unused);
        if (r == KW_OK)
            sent[cpu]++;
        else
            MUST(r == KW_EAGAIN);
    }
    MUST(kw_sem_give(&done) == KW_OK);
}

static void observe(void *arg)
{
    kw_ipi_stats_t s;
    uint32_t last = 0, i, sum = 0;

    (void)arg;
    (void)kw_atomic_inc(&ready);
    while (progress < 8u) {
        MUST(kw_ipi_get_stats(0, &s) == KW_OK);
        if (s.stale - last >= 16u) {
            last = s.stale;
            progress++;
        }
    }
    kw_atomic_set(&stop, 1);
    for (i = 1; i < 16u; i++)
        MUST(kw_sem_take(&done, KW_FOREVER) == KW_OK);
    for (i = 1; i < 16u; i++)
        sum += sent[i];
    do {
        MUST(kw_ipi_get_stats(0, &s) == KW_OK);
    } while (s.depth || s.stale < sum);
    MUST(sum == s.wakes && sum == s.stale && !s.delivered && s.max_batch == 4u);
    accepted = s.wakes;
    stale = s.stale;
    full = s.full;
    finish(0);
}

int main(void)
{
    uint32_t i;

    kw_kernel_init();
    kw_sem_init(&done, 0, 0);
    for (i = 0; i < 16u; i++)
        MUST(kw_thread_create(&worker[i], "load", i ? flood : observe, (void *)(uintptr_t)i,
                              stacks[i], sizeof stacks[i], 2, KW_CORE(i)) == KW_OK);
    MUST(kw_arch_start_secondaries() == 0xFFFFu);
    kw_kernel_start();
    return 0;
}

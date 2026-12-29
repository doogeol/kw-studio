/* Occupy every sleep slot, re-register the same live thread, then deliver different tokens in parallel.
 * 수면 슬롯을 모두 채우고 같은 스레드가 재수면한 뒤 서로 다른 식별자를 여러 코어에서 처리한다. */
#include "../kernel/test_image.h"
#include <kw/kw_ipi.h>

#define MUST(c) do { if (!(c)) finish(__LINE__); } while (0)
#define SLEEPERS 64u

static kw_thread_t control, sleepers[SLEEPERS];
static uint32_t control_stack[208], stacks[SLEEPERS][96];
static kw_ipi_token_t tokens[SLEEPERS];
KW_USED uint32_t delivered, stale, done;

FATAL_ENDS_THE_RUN

static void sleep_twice(void *arg)
{
    MUST(kw_ipi_sleep(KW_FOREVER) == KW_OK);
    if (!arg)
        MUST(kw_ipi_sleep(KW_FOREVER) == KW_OK);
    (void)kw_atomic_inc(&done);
}

static kw_ipi_token_t registered(uint32_t i, uint32_t previous)
{
    kw_ipi_token_t token;
    int r;
    do {
        r = kw_ipi_token_get(&sleepers[i], &token);
        MUST(r == KW_OK || r == KW_EAGAIN);
    } while (r != KW_OK || token.generation == previous);
    return token;
}

static void run(void *arg)
{
    kw_ipi_stats_t s;
    kw_ipi_token_t old;
    uint32_t i;

    (void)arg;
    while (kw_cores_online() != 0xFFFFu)
        kw_arch_cpu_relax();
    for (i = 0; i < SLEEPERS; i++) {
        MUST(kw_thread_create(&sleepers[i], "registered", sleep_twice, (void *)(uintptr_t)i,
                              stacks[i], sizeof stacks[i], 3, KW_CORE(1u + i % 15u)) == KW_OK);
        tokens[i] = registered(i, 0);
        MUST(tokens[i].slot == i);
    }
    MUST(kw_ipi_sleep(1) == KW_ENOSPC);
    MUST(kw_ipi_wake(0, (kw_ipi_token_t){SLEEPERS, 1}) == KW_EINVAL);
    old = tokens[0];
    MUST(kw_ipi_wake(1, old) == KW_OK);
    tokens[0] = registered(0, old.generation);
    MUST(tokens[0].slot == old.slot);

    /* Send as soon as the previous POP is visible, including while PendSV is still draining or rearming.
     * POP이 보이는 즉시 보낸다. PendSV가 다음 패킷을 검사하거나 알림을 다시 켤 때도 도착할 수 있다. */
    for (i = 0; i < 128u; i++) {
        while (*(volatile uint32_t *)0x40001170u)
            kw_arch_cpu_relax();
        MUST(kw_ipi_wake(3, old) == KW_OK);
    }
    do {
        MUST(kw_ipi_get_stats(3, &s) == KW_OK);
    } while (s.stale < 128u);
    MUST(s.stale == 128u && s.high_water == 1u && !s.delivered);
    MUST(kw_thread_join(&sleepers[0], KW_NO_WAIT) == KW_EAGAIN);
    for (i = 0; i < SLEEPERS; i++)
        MUST(kw_ipi_wake(i % 16u, tokens[SLEEPERS - 1u - i]) == KW_OK);
    for (i = 0; i < SLEEPERS; i++) {
        MUST(kw_thread_join(&sleepers[i], KW_FOREVER) == KW_OK);
        MUST(kw_ipi_token_get(&sleepers[i], &old) == KW_EAGAIN);
    }
    for (i = 0; i < 16u; i++) {
        MUST(kw_ipi_get_stats(i, &s) == KW_OK);
        MUST(!s.depth && !s.full && s.delivered + s.stale == s.wakes);
        delivered += s.delivered;
        stale += s.stale;
    }
    MUST(delivered == 65u && stale == 128u && kw_atomic_get(&done) == SLEEPERS);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_thread_create(&control, "control", run, NULL, control_stack, sizeof control_stack, 1, KW_CORE(0)) == KW_OK);
    MUST(kw_arch_start_secondaries() == 0xFFFFu);
    kw_kernel_start();
    return 0;
}

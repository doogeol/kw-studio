/* A sender cannot choose the destination's vector. Test all 240 ordered pairs on real NVIC entries.
 * 송신자는 수신 측 벡터를 선택하지 못한다. 송수신 조합 240개를 실제 NVIC 진입으로 검사한다. */
#include "../kernel/test_image.h"

#define MUST(c) do { if (!(c)) finish(__LINE__); } while (0)

static kw_thread_t senders[16];
static uint32_t stacks[16][180];
static uint32_t sources[16];
static kw_sem_t done;
KW_USED uint32_t pairs;

FATAL_ENDS_THE_RUN

static void check(void *arg)
{
    uint32_t src = (uint32_t)(uintptr_t)arg, dst = kw_arch_core_id(), ipsr;

    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    MUST(src < 16u && dst != src && ipsr == 240u + dst);
    MUST((sources[dst] & KW_CORE(src)) == 0u);
    sources[dst] |= KW_CORE(src);
    (void)kw_atomic_inc(&pairs);
}

static void sender(void *arg)
{
    uint32_t src = (uint32_t)(uintptr_t)arg, i;

    MUST(kw_core_id() == src);
    MUST(*(volatile uint32_t *)0xE000E11Cu == KW_CORE(src));
    while (kw_cores_online() != 0xFFFFu)
        kw_arch_cpu_relax();
    MUST(*(volatile uint32_t *)0x40001068u == 0xFFFFu);
    MUST(kw_smp_call(0xFFFFu ^ KW_CORE(src), check, arg) == KW_OK);
    if (src) {
        (void)kw_sem_give(&done);
        return;
    }
    for (i = 1; i < 16u; i++)
        MUST(kw_sem_take(&done, KW_FOREVER) == KW_OK);
    for (i = 0; i < 16u; i++) {
        MUST(sources[i] == (0xFFFFu ^ KW_CORE(i)));
        MUST(*(volatile uint32_t *)(0x40001118u + 32u * i) == 15u);
    }
    finish(0);
}

int main(void)
{
    uint32_t i;

    kw_kernel_init();
    kw_sem_init(&done, 0, 0);
    for (i = 0; i < 16u; i++)
        MUST(kw_thread_create(&senders[i], "sender", sender, (void *)(uintptr_t)i, stacks[i],
                              sizeof stacks[i], 3, KW_CORE(i)) == KW_OK);
    MUST(kw_arch_start_secondaries() == 0xFFFFu);
    kw_kernel_start();
    return 0;
}

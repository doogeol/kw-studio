/* kw_arch_irq_pend(): one run of the handler for each request, whichever core asks, with interrupts masked and a lock held as
 * well, and while the line is off when it goes on.
 * kw_arch_irq_pend()는 어느 코어가 요청하든 요청마다 핸들러를 한 번씩 실행한다. 인터럽트를 마스킹하고 잠금을 잡은 경우와
 * 라인이 꺼져 있을 때 요청한 뒤 켜는 경우도 같다. */
#include "test_image.h"
#include <kw/drv_arch.h>

#define ROUNDS 200u
/* A line that nothing raises: TEST_LINE of test_image.h, but on QEMU a timer has that one.
 * 아무도 발생시키지 않는 라인이다. test_image.h의 TEST_LINE을 쓰지만 QEMU에서는 타이머가 그 라인을 쓴다. */
#ifndef PEND_LINE
#define PEND_LINE 3u
#endif

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, rounds;

static volatile uint32_t runs;
static kw_spinlock_t lock;
static kw_thread_t t[KW_CFG_NUM_CORES];
static uint32_t s[KW_CFG_NUM_CORES][160];
static uint32_t next_core;

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

void kw_irq_dispatch(uint32_t line)
{
    if (line != PEND_LINE)
        finish(0xE002);
    if (kw_arch_core_id() != KW_CFG_IRQ_CORE)
        finish(0xE003);
    runs++;
}

static int runs_become(uint32_t n)
{
    uint32_t i;

    for (i = 0; i < 100000u && runs != n; i++)
        __asm volatile("nop");
    for (i = 0; i < 200u; i++)                  /* and stay so / 그 상태를 유지한다 */
        __asm volatile("nop");
    return runs == n;
}

/* On every core in turn.
 * 각 코어에서 차례로 실행한다. */
static void one(void *arg)
{
    uint32_t core = (uint32_t)(uintptr_t)arg, i, key, n;

    while (*(volatile uint32_t *)&next_core != core)
        (void)kw_thread_sleep(1);
    MUST(kw_arch_core_id() == core);
    if (core == 0u) {                           /* the request of main() / main()에서 보낸 요청 */
        MUST(runs == 0u && kw_arch_irq_enable(PEND_LINE, 1) == KW_OK);
        MUST(runs_become(1));
    }
    for (i = 0; i < ROUNDS; i++) {
        n = runs;
        key = kw_spin_lock(&lock);
        kw_arch_irq_pend(PEND_LINE);
        MUST(core != KW_CFG_IRQ_CORE || runs == n);     /* masked here: it waits for the unlock
                                                         * 여기서는 마스킹돼 잠금 해제를 기다린다 */
        kw_spin_unlock(&lock, key);
        MUST(runs_become(n + 1u));
        rounds++;
    }
    kw_arch_irq_disable(PEND_LINE);
    kw_arch_irq_sync(PEND_LINE);
    n = runs;
    kw_arch_irq_pend(PEND_LINE);
    MUST(runs_become(n));
    MUST(kw_arch_irq_enable(PEND_LINE, 1) == KW_OK);
    MUST(runs_become(n + 1u));
    kw_arch_irq_pend(KW_ARCH_NUM_IRQS);         /* no such line / 그런 라인이 없다 */
    MUST(runs_become(n + 1u));
    if (core + 1u == KW_CFG_NUM_CORES)
        finish(0);
    next_core = core + 1u;
}

int main(void)
{
    uint32_t c;

    kw_kernel_init();
    kw_arch_irq_pend(PEND_LINE);                /* boot code, before the line is on / 라인을 켜기 전의 부트 코드 */
    for (c = 0; c < KW_CFG_NUM_CORES; c++)
        (void)kw_thread_create(&t[c], "pend", one, (void *)(uintptr_t)c, s[c], sizeof(s[c]), 3, 1u << c);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

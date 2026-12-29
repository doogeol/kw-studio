/* Exercise every external line except the IPI, from core 0.
 * 코어 0에서 IPI를 제외한 모든 외부 인터럽트 라인을 시험한다. */
#include "../kernel/test_image.h"

#define LINES 224u
#define MUST(c) do { if (!(c)) finish(__LINE__); } while (0)

static kw_thread_t judge;
static uint32_t stack[256];
static kw_sem_t done;
static uint32_t hits[LINES];
KW_USED uint32_t served;

FATAL_ENDS_THE_RUN

void kw_irq_dispatch(uint32_t line)
{
    uint32_t cpu = kw_arch_core_id();

    MUST(line < LINES && cpu == line % 16u);
    (void)kw_atomic_inc(&hits[line]);
    (void)kw_atomic_or(&served, KW_CORE(cpu));
    (void)kw_sem_give(&done);
}

static void verify(uint32_t round)
{
    uint32_t i;

    for (i = 0; i < LINES; i++)
        MUST(kw_sem_take(&done, KW_FOREVER) == KW_OK);
    for (i = 0; i < LINES; i++)
        MUST(kw_atomic_get(&hits[i]) == round);
    MUST(kw_atomic_get(&served) == KW_CORE_MASK_ALL);
}

static void run(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 224; i <= 240; i++) {
        MUST(kw_arch_irq_enable(i, 1) == KW_EINVAL);
        kw_arch_irq_disable(i);
        kw_arch_irq_sync(i);
        kw_arch_irq_pend(i);
    }
    for (i = 0; i < LINES; i++)
        MUST(kw_arch_irq_enable(i, 1) == KW_OK);
    verify(1);
    for (i = 0; i < LINES; i++)
        kw_arch_irq_pend(i);
    verify(2);
    for (i = 0; i < LINES; i++)
        kw_arch_irq_disable(i);
    for (i = 0; i < LINES; i++) {
        kw_arch_irq_sync(i);
        kw_arch_irq_pend(i);
    }
    MUST(kw_sem_take(&done, 5) == KW_ETIMEOUT);
    for (i = 0; i < LINES; i++)
        MUST(kw_arch_irq_enable(i, 1) == KW_OK);
    verify(3);
    finish(0);
}

int main(void)
{
    uint32_t i;

    kw_kernel_init();
    MUST((*(volatile uint32_t *)0xE000E004u & 15u) == 7u);  /* ICTR: 8 groups including IRQ 239 / IRQ 239 포함 8그룹 */
    kw_sem_init(&done, 0, 0);
    MUST(kw_arch_irq_enable(1, 1) == KW_EINVAL);
    for (i = 0; i < LINES; i++)
        kw_arch_irq_pend(i);
    MUST(kw_thread_create(&judge, "irq", run, NULL, stack, sizeof stack, 2, KW_CORE(0)) == KW_OK);
    MUST(kw_arch_start_secondaries() == KW_CORE_MASK_ALL);
    kw_kernel_start();
    return 0;
}

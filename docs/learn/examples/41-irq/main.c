#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/fmt.h>
#include "devicetree_generated.h"
#include "test_host.h"

_Static_assert(KW_CFG_NUM_CORES == 1, "같은 코어에서 시간을 재세요");
static kw_thread_t thread;
static uint32_t stack[256];
static volatile uint32_t stamp, hits;

void kw_irq_dispatch(uint32_t line)
{
    if (line == KW_DT_LINE0_IRQ) {
        stamp = kw_arch_cycles_local();
        hits++;
    }
}

/* 요청 직전부터 처리기에 들어갈 때까지. 출력은 두 번 다 잰 뒤에 한다. */
static uint32_t sample(uint32_t loops)
{
    uint32_t old = hits;
    uint32_t key = kw_irq_lock();
    uint32_t start = kw_arch_cycles_local();
    kw_arch_irq_pend(KW_DT_LINE0_IRQ);
    while (loops--)
        __asm volatile("nop");
    if (hits != old)
        test_exit(1);
    kw_irq_unlock(key);
    while (hits == old) { }
    return stamp - start;
}

static void measure(void *arg)
{
    char line[112];
    (void)arg;
    if (kw_arch_irq_enable(KW_DT_LINE0_IRQ, 3) != KW_OK)
        test_exit(2);
    uint32_t a = sample(0);
    uint32_t b = sample(32);
    kw_arch_irq_disable(KW_DT_LINE0_IRQ);
    int n = kw_snprintf(line, sizeof line, "IRQ %u, 횟수 %lu, 지연 %lu → %lu 사이클\n",
                        (unsigned)KW_DT_LINE0_IRQ, (unsigned long)hits,
                        (unsigned long)a, (unsigned long)b);
    if (n <= 0 || n >= (int)sizeof line)
        test_exit(3);
    for (int i = 0; i < n; ++i)
        test_putc(line[i]);
    test_exit(hits == 2 && a > 0 && b > a ? 0u : 4u);
}

int main(void)
{
    kw_kernel_init();
    if (kw_thread_create(&thread, "irq", measure, NULL, stack, sizeof stack, 3, KW_AFFINITY_ANY) != KW_OK)
        test_exit(5);
    kw_kernel_start();
    return 0;
}

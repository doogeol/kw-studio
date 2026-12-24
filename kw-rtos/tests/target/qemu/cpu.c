/* Single facts of arch/arm on ARMv7-M, each in a thread of the running kernel:
 *   time      the tick has the period that KW_CFG_CPU_HZ and KW_CFG_TICK_HZ say, against a timer of the chip
 *   priority  SysTick and PendSV have the lowest urgency, and a priority of the devicetree arrives in the controller
 *   code      kw_arch_code_sync(): code that is written into RAM runs, also when it replaces code that has run
 *   cache     the maintenance by address leaves the contents alone (QEMU has no caches: this shows no more)
 *   control   threads are privileged and run on PSP, handlers on MSP */
#include "../kernel/test_image.h"
#include <kw/drv_arch.h>

#define SHPR3     (*(volatile uint32_t *)0xE000ED20u)
#define IPR(line) (((volatile uint8_t *)0xE000E400u)[line])
#define TIMER1    ((volatile uint32_t *)KW_DT_TIMER1_REG_BASE)      /* CTRL, VALUE, RELOAD, INTCLEAR */

/* The runner reads these. */
KW_USED volatile uint32_t failed_at, stage, cycles_per_tick;

static kw_thread_t tmain;
static uint32_t smain[256];
static uint32_t words[16] __attribute__((aligned(32)));

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

static void check_time(void)
{
    uint32_t from, to;
    kw_tick_t t;

    TIMER1[0] = 0;                              /* no longer the time limit: counts down from the top, without interrupt */
    TIMER1[1] = TIMER1[2] = 0xFFFFFFFFu;
    TIMER1[0] = 1u;
    for (t = kw_tick_get(); kw_tick_get() == t; ) { }
    from = TIMER1[1];
    for (t = kw_tick_get(); kw_tick_get() < t + 100u; ) { }
    to = TIMER1[1];
    cycles_per_tick = (from - to + 50u) / 100u;
    MUST(cycles_per_tick >= KW_CFG_CPU_HZ / KW_CFG_TICK_HZ - 1u && cycles_per_tick <= KW_CFG_CPU_HZ / KW_CFG_TICK_HZ + 1u);
}

static void check_priorities(void)
{
    uint32_t p, lowest = 0xFFu & ~(0xFFu >> KW_DT_IRQ_PRIO_BITS);

    MUST(((SHPR3 >> 16) & lowest) == lowest && ((SHPR3 >> 24) & lowest) == lowest);
    for (p = 0; p < KW_DT_IRQ_PRIO_LEVELS; p++) {
        MUST(kw_arch_irq_enable(KW_DT_TIMER1_IRQ, p) == KW_OK);
        MUST(IPR(KW_DT_TIMER1_IRQ) == (p << (8 - KW_DT_IRQ_PRIO_BITS)));
        MUST((*(volatile uint32_t *)0xE000E100u >> KW_DT_TIMER1_IRQ) & 1u);
        kw_arch_irq_disable(KW_DT_TIMER1_IRQ);
        MUST(((*(volatile uint32_t *)0xE000E100u >> KW_DT_TIMER1_IRQ) & 1u) == 0u);
    }
}

static void check_code(void)
{
    uint32_t i;
    int (*fn)(void) = (int (*)(void))((uintptr_t)words | 1u);

    for (i = 0; i < 200u; i++) {
        words[0] = 0x47702000u | (i & 0xFFu);    /* movs r0, #i; bx lr */
        kw_arch_code_sync(words, 4);
        MUST(fn() == (int)(i & 0xFFu));
    }
}

static void check_cache(void)
{
    uint32_t i;

    for (i = 0; i < 16u; i++)
        words[i] = i * 0x01010101u;
    kw_arch_dcache_clean(words, sizeof(words));
    kw_arch_dcache_invalidate(words, sizeof(words));
    for (i = 0; i < 16u; i++)
        MUST(((volatile uint32_t *)words)[i] == i * 0x01010101u);
}

static void check_control(void)
{
    uint32_t control;

    __asm volatile("mrs %0, control" : "=r"(control));
    MUST((control & 3u) == 2u && !kw_is_in_isr());
}

static void main_thread(void *arg)
{
    static void (*const checks[])(void) = { check_time, check_priorities, check_code, check_cache, check_control };

    (void)arg;
    for (stage = 0; stage < sizeof(checks) / sizeof(checks[0]); stage++)
        checks[stage]();
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 4, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

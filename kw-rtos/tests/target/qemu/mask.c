/* What the kernel masks, with PRIMASK and with BASEPRI (KW_CFG_KERNEL_IRQ_PRIO), seen from a real interrupt line that is
 * pending all the time: nothing comes through while the kernel mask is set, everything at once behind it; boot code
 * counts as masked; a stricter mask of somebody else stays. With BASEPRI a line that is more urgent than the kernel is
 * refused, and if it is switched on behind the back of the kernel it interrupts the kernel, too. */
#include "../kernel/test_image.h"
#include <kw/drv_arch.h>

#define ICSR      (*(volatile uint32_t *)0xE000ED04u)
#define PENDSVSET (1u << 28)
#define TIMER0_ACK (*(volatile uint32_t *)(KW_DT_TIMER0_REG_BASE + 0xCu) = 1u)
#define TIMER1    ((volatile uint32_t *)KW_DT_TIMER1_REG_BASE)      /* CTRL, VALUE, RELOAD, INTCLEAR */
#define ROUNDS    2000u
#define PRIO      ((KW_CFG_KERNEL_IRQ_PRIO + 0u) >> (8 - KW_DT_IRQ_PRIO_BITS))   /* most urgent level that the kernel masks */

/* The runner reads these. */
KW_USED volatile uint32_t runs, urgent, rounds, failed_at, switched, in_lock;

static volatile uint32_t locked, order;
static kw_sem_t sem;
static kw_thread_t tmain, thigh;
static uint32_t smain[200], shigh[96];

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

static uint32_t primask(void) { uint32_t v; __asm volatile("mrs %0, primask" : "=r"(v)); return v; }
static uint32_t basepri(void) { uint32_t v; __asm volatile("mrs %0, basepri" : "=r"(v)); return v; }

void kw_irq_dispatch(uint32_t line)
{
#if KW_CFG_KERNEL_IRQ_PRIO
    if (line == KW_DT_TIMER1_IRQ) {             /* the urgent one: must not call the kernel, may come at any time */
        TIMER1[3] = 1u;
        in_lock += locked;
        urgent++;
        return;
    }
#endif
    if (line != TEST_LINE)
        finish(0xDEADu);                        /* the time limit of bench.c */
    if (locked)
        in_lock = 0x80000000u;
    MUST(kw_is_in_isr());
    TIMER0_ACK;
    runs++;
    (void)kw_sem_give(&sem);
}

static void high(void *arg)                     /* woken by every interrupt: a switch out of the handler */
{
    (void)arg;
    for (;;) {
        MUST(kw_sem_take(&sem, KW_FOREVER) == KW_OK);
        MUST(!locked && !kw_is_in_isr() && basepri() == 0u && primask() == 0u);
        order = 0x600D;
        switched++;
    }
}

static void check_nesting(void)
{
    kw_key_t a = kw_irq_lock(), b = kw_irq_lock();

    MUST(KW_ARCH_KEY_UNMASKED(a) && !KW_ARCH_KEY_UNMASKED(b));
    kw_irq_unlock(b);
#if KW_CFG_KERNEL_IRQ_PRIO
    MUST(basepri() == KW_CFG_KERNEL_IRQ_PRIO && primask() == 0u);
#else
    MUST(primask() == 1u && basepri() == 0u);
#endif
    kw_irq_unlock(a);
    MUST(primask() == 0u && basepri() == 0u);
#if KW_CFG_KERNEL_IRQ_PRIO > 0x20
    __asm volatile("msr basepri, %0" : : "r"(0x20u));   /* stricter than the kernel: it must not make it weaker */
    a = kw_irq_lock();
    MUST(a == 0x20u && basepri() == 0x20u);
    kw_irq_unlock(a);
    MUST(basepri() == 0x20u);
    __asm volatile("msr basepri, %0" : : "r"(0u));
    MUST(kw_arch_irq_enable(KW_DT_TIMER1_IRQ, PRIO - 1u) == KW_EINVAL);
#endif
}

static void main_thread(void *arg)
{
    uint32_t i, n, before;
    kw_key_t key;

    (void)arg;
    check_nesting();
    MUST(kw_arch_irq_enable(TEST_LINE, PRIO) == KW_OK);
#if KW_CFG_KERNEL_IRQ_PRIO > 0x20
    /* No call of kw-rtos lets such a line in: the controller itself. Every 911 cycles. */
    TIMER1[0] = 0;
    TIMER1[1] = TIMER1[2] = 911u;
    TIMER1[3] = 1u;
    TIMER1[0] = 9u;
    ((volatile uint8_t *)0xE000E400u)[KW_DT_TIMER1_IRQ] = 0x20u;
    *(volatile uint32_t *)0xE000E100u = 1u << KW_DT_TIMER1_IRQ;
#endif
    for (i = 0; i < ROUNDS; i++) {
        key = kw_irq_lock();
        locked = 1;
        before = runs;
        for (n = i % 97u; n; n--)
            __asm volatile("nop");
        MUST(runs == before && ((KW_CFG_KERNEL_IRQ_PRIO != 0) || primask() == 1u));
        order = 1;
        if (i % 5u == 0) {                      /* a switch asked for under the mask is taken by the unlock, not later */
            (void)kw_sem_give(&sem);
            MUST(order == 1u && (ICSR & PENDSVSET));
        }
        locked = 0;
        kw_irq_unlock(key);
        if (i % 5u == 0)
            MUST(order == 0x600Du);
        rounds++;
    }
    MUST(runs > 20u && switched > ROUNDS / 5u);
#if KW_CFG_KERNEL_IRQ_PRIO > 0x20
    MUST(urgent > 20u && in_lock > 0u && in_lock < 0x80000000u);
#else
    MUST(in_lock == 0u);
#endif
    finish(0);
}

int main(void)
{
    kw_key_t key;

    /* Boot code counts as masked: the key says so, and a call that would block refuses. PRIMASK really is set. */
    key = kw_irq_lock();
    MUST(!KW_ARCH_KEY_UNMASKED(key) && primask() == 1u);
    kw_irq_unlock(key);
    MUST(primask() == 1u);
    kw_kernel_init();
    kw_sem_init(&sem, 0, 1);
    MUST(kw_sem_take(&sem, 5) == KW_EISR);
    MUST(primask() == 1u);
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 7, KW_AFFINITY_ANY);
    (void)kw_thread_create(&thigh, "high", high, NULL, shigh, sizeof(shigh), 3, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

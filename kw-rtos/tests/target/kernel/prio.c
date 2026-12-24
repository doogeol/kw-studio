/* Four device lines whose priorities lie in one word of the interrupt controller: enabling one leaves those of the others
 * alone, whatever the order, and the requests are served as the priorities say. The program has the handler of the lines
 * (KW_CFG_DRIVER_MODEL=0). Runner: run_checks.py. */
#include "test_image.h"
#include <kw/drv_arch.h>

#define FIRST ((uint32_t)KW_DT_LINE0_IRQ)       /* prio.overlay.dts */
#define LINES 4u
#define ISER  (*(volatile uint32_t *)0xE000E100u)
#define ISPR  (*(volatile uint32_t *)0xE000E200u)
#define IPR   (((volatile uint32_t *)0xE000E400u)[FIRST / 4u])
#define BIT(n) (1u << (FIRST + (n)))
_Static_assert(KW_DT_LINE0_IRQ % 4 == 0 && KW_DT_LINE3_IRQ == KW_DT_LINE0_IRQ + 3, "the priorities share a word");

/* The runner reads these. */
KW_USED volatile uint32_t failed_at, orders, served;

static const uint8_t prio[LINES] = { 3, 1, 2, 1 };      /* 0 is above the kernel in an image with KW_CFG_KERNEL_IRQ_PRIO */
static volatile uint32_t trail, raise[LINES];   /* a digit for each handler that starts, 9 for one that ends; what it pends */
static kw_thread_t tmain;
static uint32_t smain[160];

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

void kw_irq_dispatch(uint32_t line)
{
    uint32_t n = line - FIRST;

    MUST(n < LINES);
    trail = trail * 16u + n;
    if (raise[n]) {
        ISPR = raise[n];
        __asm volatile("dsb\n isb" : : : "memory");
    }
    trail = trail * 16u + 9u;
    served++;
}

/* Pends the lines at once and returns the order in which their handlers started and ended. */
static uint32_t request(uint32_t bits)
{
    kw_key_t key = kw_irq_lock();

    trail = 0;
    ISPR = bits;
    __asm volatile("dsb\n isb" : : : "memory");
    MUST(trail == 0);
    kw_irq_unlock(key);
    __asm volatile("isb");
    return trail;
}

static void main_thread(void *arg)
{
    uint32_t first, k, n, word;

    (void)arg;
    for (first = 0; first < 2u * LINES; first++) {      /* every line first, upwards and downwards */
        for (n = 0; n < LINES; n++) {
            MUST(kw_arch_irq_enable(FIRST + n, 2) == KW_OK);
            kw_arch_irq_disable(FIRST + n);
        }
        word = 0x02020202u << (8 - KW_DT_IRQ_PRIO_BITS);
        MUST(IPR == word);
        for (k = 0; k < LINES; k++) {
            n = (first < LINES ? first + k : first - k) % LINES;
            MUST(kw_arch_irq_enable(FIRST + n, prio[n]) == KW_OK);
            word = (word & ~(0xFFu << (8u * n))) | (uint32_t)prio[n] << (8u * n + 8u - KW_DT_IRQ_PRIO_BITS);
            MUST(IPR == word);
        }
        MUST((ISER & (BIT(LINES) - BIT(0))) == BIT(LINES) - BIT(0));
        MUST(request(BIT(0) | BIT(1) | BIT(2) | BIT(3)) == 0x19392909u);     /* one priority: the lower number first */
        raise[0] = BIT(1) | BIT(2);                     /* both are more urgent than line 0 and interrupt it */
        raise[1] = BIT(3);                              /* the same priority: it waits */
        MUST(request(BIT(0)) == 0x01939299u);
        raise[0] = raise[1] = 0;
        orders++;
    }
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

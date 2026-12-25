/* doc/kernel/interrupts.md: data shared with an interrupt handler; a function on every core. */
#include "doc_snip.h"
#include <kw/kw_atomic.h>

/* doc:begin spin */
static struct {
    kw_spinlock_t lock;                             /* all zero: free */
    uint32_t bytes, errors;                         /* belong together: never seen half changed */
} rx;

static void rx_isr(void *arg)                       /* interrupt handler, on any core */
{
    uint32_t key = kw_spin_lock(&rx.lock);

    rx.bytes += *(const uint32_t *)arg;
    rx.errors++;
    kw_spin_unlock(&rx.lock, key);
}

static void report(void)                            /* thread */
{
    uint32_t key = kw_spin_lock(&rx.lock), bytes = rx.bytes, errors = rx.errors;

    kw_spin_unlock(&rx.lock, key);                  /* a few instructions, then the long part */
    doc_print("%u bytes, %u errors\n", bytes, errors);
}
/* doc:end spin */

/* doc:begin call */
static kw_atomic_t cores_done;

static void set_up_core(void *arg)                  /* interrupts are masked: short, never waits */
{
    (void)arg;
    (void)kw_atomic_or(&cores_done, KW_CORE(kw_core_id()));
}

static void on_every_core(void)
{
    (void)kw_smp_call(KW_AFFINITY_ANY, set_up_core, NULL);      /* returns when all of them are done */
    doc_print("every online core: %s\n", kw_atomic_get(&cores_done) == kw_cores_online() ? "yes" : "no");
}
/* doc:end call */

void doc_main(void)
{
    static const uint32_t n = 64;

    doc_interrupt(rx_isr, (void *)(uintptr_t)&n);
    doc_interrupt(rx_isr, (void *)(uintptr_t)&n);
    report();
    on_every_core();
}

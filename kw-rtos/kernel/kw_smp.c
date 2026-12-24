/* kw-rtos inter-processor interrupts and cross-core calls.
 *
 * One hardware IPI line per core. An IPI always asks the target core to run
 * its scheduler (a switch request that finds nothing to do is harmless), and
 * it runs the function published by kw_smp_call() if that core's flag is up.
 * Each flag word has one writer at a time: the caller sets it before raising
 * the interrupt, the target clears it when the function has returned. */
#include "kw_internal.h"

static int cannot_wait(void)
{
    kw_key_t key = kw_arch_irq_save();
    int no = kw_noblock(key);

    kw_arch_irq_restore(key);
    return no;
}

#if KW_CFG_NUM_CORES > 1
static kw_mutex_t call_mutex;           /* one cross-core call at a time */
static void (*call_fn)(void *);
static void *call_arg;
static uint32_t call_pending[KW_CFG_NUM_CORES];     /* 1: this core still has to run it */

void kw_smp_init(void)
{
    uint32_t i;
    for (i = 0; i < KW_CFG_NUM_CORES; i++)
        call_pending[i] = 0;
    call_fn = NULL;
    call_arg = NULL;
    kw_mutex_init(&call_mutex);
}

int kw_smp_calling(const kw_thread_t *t)
{
    return call_mutex.owner == t;
}

/* IPI interrupt entry, on the target core. Its priority is the least urgent one, so fn needs the mask here too. */
void kw_ipi_isr(void)
{
    uint32_t core = kw_arch_core_id();
    kw_key_t key;

    if (kw_atomic_get_relaxed(&call_pending[core])) {
        kw_smp_mb();                    /* the flag was written after fn and arg */
        key = kw_arch_irq_save();
        call_fn(call_arg);
        kw_arch_irq_restore(key);
        kw_smp_mb();
        kw_arch_store(&call_pending[core], 0u);
    }
    kw_arch_pend_switch();              /* a switch that finds nothing to do is harmless */
}

int kw_smp_call(uint32_t core_mask, void (*fn)(void *), void *arg)
{
    kw_key_t key;
    uint32_t self, c;
    int r;

    core_mask &= kw_cores_online();
    if (!fn || !core_mask)
        return KW_EINVAL;
    if (cannot_wait())                  /* with interrupts masked another core that waits for us would never answer */
        return KW_EISR;
    r = kw_mutex_lock(&call_mutex, KW_FOREVER);
    if (r != KW_OK)
        return r;

    call_fn = fn;
    call_arg = arg;
    kw_smp_mb();

    /* Our own core runs it directly; the others get an IPI. Interrupts are
     * masked so we cannot migrate between reading the core id and using it. */
    key = kw_arch_irq_save();
    self = kw_arch_core_id();
    for (c = 0; c < KW_CFG_NUM_CORES; c++)
        if ((core_mask & (1u << c)) && c != self) {
            kw_arch_store(&call_pending[c], 1u);
            kw_smp_mb();
            kw_arch_ipi(c);
        }
    if (core_mask & (1u << self))
        fn(arg);
    kw_arch_irq_restore(key);

    /* Wait with interrupts enabled, so this core keeps serving IPIs. */
    for (c = 0; c < KW_CFG_NUM_CORES; c++)
        while (kw_atomic_get_relaxed(&call_pending[c])) {
            kw_arch_irq_restore(kw_arch_irq_save());
            kw_arch_cpu_relax();
        }
    r = kw_mutex_unlock(&call_mutex);
    key = kw_arch_irq_save();
    c = kw_current()->abort_req;
    kw_arch_irq_restore(key);
    if (c)
        kw_thread_yield();              /* an abort has waited for this: kw_sched_swap() takes the thread out */
    return r;
}

#else /* one core */
void kw_smp_init(void) { }
void kw_ipi_isr(void) { }

int kw_smp_call(uint32_t core_mask, void (*fn)(void *), void *arg)
{
    kw_key_t key;

    if (!fn || !(core_mask & kw_cores_online()))
        return KW_EINVAL;
    if (cannot_wait())
        return KW_EISR;
    key = kw_arch_irq_save();
    fn(arg);
    kw_arch_irq_restore(key);
    return KW_OK;
}
#endif

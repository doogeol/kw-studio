/* kw-rtos inter-processor interrupts and cross-core calls.
 *
 * One hardware IPI line per core is enough: the reason travels in a
 * per-core pending word. The sender ORs the reason bits in and interrupts
 * the target; the target's handler (kw_ipi_isr) takes and serves them all.
 *
 *   KW_IPI_RESCHED  the scheduler picked this core for a thread: pend the
 *                   context switch. This is how wake-ups, preemption,
 *                   suspension and migration reach a thread on another core.
 *   KW_IPI_CALL     run the function published by kw_smp_call().
 */
#include "kw_internal.h"

static uint32_t ipi_pending[KW_CFG_NUM_CORES];

static kw_mutex_t call_mutex;           /* one cross-core call at a time */
static void (*call_fn)(void *);
static void *call_arg;
static uint32_t call_remaining;         /* cores that still have to run it */

void kw_smp_init(void)
{
    uint32_t i;
    for (i = 0; i < KW_CFG_NUM_CORES; i++)
        ipi_pending[i] = 0;
    call_fn = NULL;
    call_arg = NULL;
    call_remaining = 0;
    kw_mutex_init(&call_mutex);
}

void kw_ipi_raise(uint32_t core, uint32_t reason)
{
    (void)__atomic_or_fetch(&ipi_pending[core], reason, __ATOMIC_SEQ_CST);
    kw_arch_ipi(core);
}

/* IPI interrupt entry, on the target core. */
void kw_ipi_isr(void)
{
    uint32_t core = kw_arch_core_id();
    uint32_t reasons = __atomic_exchange_n(&ipi_pending[core], 0u,
                                           __ATOMIC_SEQ_CST);

    if (reasons & KW_IPI_CALL) {
        /* call_fn/call_arg are stable while our bit is in call_remaining. */
        call_fn(call_arg);
        (void)__atomic_and_fetch(&call_remaining, ~(1u << core),
                                 __ATOMIC_SEQ_CST);
    }
    if (reasons & KW_IPI_RESCHED)
        kw_arch_pend_switch();
}

int kw_smp_call(uint32_t core_mask, void (*fn)(void *), void *arg)
{
    kw_key_t key;
    uint32_t self, c;
    int r;

    if (!fn)
        return KW_EINVAL;
    if (kw_arch_in_isr())
        return KW_EISR;
    r = kw_mutex_lock(&call_mutex, KW_FOREVER);
    if (r != KW_OK)
        return r;

    core_mask &= kw_cores_online();
    call_fn = fn;
    call_arg = arg;
    __atomic_store_n(&call_remaining, core_mask, __ATOMIC_SEQ_CST);

    /* Our own core runs it directly; the others get an IPI. Interrupts are
     * masked so we cannot migrate between reading the core id and using it. */
    key = kw_arch_irq_save();
    self = kw_arch_core_id();
    for (c = 0; c < KW_CFG_NUM_CORES; c++)
        if ((core_mask & (1u << c)) && c != self)
            kw_ipi_raise(c, KW_IPI_CALL);
    if (core_mask & (1u << self)) {
        fn(arg);
        (void)__atomic_and_fetch(&call_remaining, ~(1u << self),
                                 __ATOMIC_SEQ_CST);
    }
    kw_arch_irq_restore(key);

    /* Wait with interrupts enabled, so this core keeps serving IPIs. */
    while (__atomic_load_n(&call_remaining, __ATOMIC_SEQ_CST)) {
        kw_arch_irq_restore(kw_arch_irq_save());
        kw_arch_cpu_relax();
    }
    return kw_mutex_unlock(&call_mutex);
}

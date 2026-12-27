/* kw-rtos inter-processor interrupts and cross-core calls.
 *
 * One hardware IPI line per core. An IPI always asks the target core to run
 * its scheduler (a switch request that finds nothing to do is harmless), and
 * it runs the function published by kw_smp_call() if that core's flag is up.
 * Each flag word has one writer at a time: the caller sets it before raising
 * the interrupt, the target clears it when the function has returned.
 * kw-rtos의 프로세서 간 인터럽트와 코어 간 호출이다. 코어마다 하드웨어 IPI 라인 하나를 쓴다. IPI는 항상 대상 코어에 스케줄러
 * 실행을 요청한다. 전환할 일이 없어도 무해하다. 해당 코어의 플래그가 켜져 있으면 kw_smp_call()이 공개한 함수도 실행한다. 각
 * 플래그 워드에는 한 번에 한 곳에서만 쓴다. 호출자가 인터럽트를 발생시키기 전에 설정하고 대상 코어는 함수가 반환하면 지운다. */
#include "kw_internal.h"

static int cannot_wait(void)
{
    kw_key_t key = kw_arch_irq_save();
    int no = kw_noblock(key);

    kw_arch_irq_restore(key);
    return no;
}

#if KW_CFG_NUM_CORES > 1
static kw_mutex_t call_mutex;           /* one cross-core call at a time / 코어 간 호출은 한 번에 하나만 실행한다 */
static void (*call_fn)(void *);
static void *call_arg;
static uint32_t call_pending[KW_CFG_NUM_CORES];     /* 1: this core still has to run it / 1이면 이 코어가 아직 실행해야 함 */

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

/* IPI interrupt entry, on the target core. Its priority is the least urgent one, so fn needs the mask here too.
 * 대상 코어의 IPI 인터럽트 진입점이다. 우선순위가 가장 낮으므로 여기서도 fn을 실행할 때 인터럽트를 막아야 한다. */
void kw_ipi_isr(void)
{
    uint32_t core = kw_arch_core_id();
    kw_key_t key;

    if (kw_atomic_get_relaxed(&call_pending[core])) {
        kw_smp_mb();                    /* the flag was written after fn and arg / fn과 arg를 쓴 뒤 플래그를 설정했다 */
        key = kw_arch_irq_save();
        call_fn(call_arg);
        kw_arch_irq_restore(key);
        kw_smp_mb();
        kw_arch_store(&call_pending[core], 0u);
    }
    kw_arch_pend_switch();              /* a switch that finds nothing to do is harmless
                                         * 전환할 일이 없어도 전환 요청은 무해하다 */
}

int kw_smp_call(uint32_t core_mask, void (*fn)(void *), void *arg)
{
    kw_key_t key;
    uint32_t self, c;
    int r;

    core_mask &= kw_cores_online();
    if (!fn || !core_mask)
        return KW_EINVAL;
    if (cannot_wait())                  /* with interrupts masked another core that waits for us would never answer
                                         * 인터럽트를 막으면 이 코어를 기다리는 다른 코어가 영원히 응답하지 못한다 */
        return KW_EISR;
    r = kw_mutex_lock(&call_mutex, KW_FOREVER);
    if (r != KW_OK)
        return r;

    call_fn = fn;
    call_arg = arg;
    kw_smp_mb();

    /* Our own core runs it directly; the others get an IPI. Interrupts are
     * masked so we cannot migrate between reading the core id and using it.
     * 현재 코어는 직접 실행하고 다른 코어에는 IPI를 보낸다. 코어 번호를 읽고 사용하는 사이에 이동하지 않도록 인터럽트를
     * 막는다. */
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

    /* Wait with interrupts enabled, so this core keeps serving IPIs.
     * 이 코어가 계속 IPI를 처리할 수 있도록 인터럽트를 켜고 기다린다. */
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
        kw_thread_yield();              /* an abort has waited for this: kw_sched_swap() takes the thread out
                                         * 강제 종료 요청이 이 시점을 기다렸다. kw_sched_swap()이 스레드를 제거한다. */
    return r;
}

#else /* one core / 단일 코어 */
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

/* Cross-core calls share one record. A target clears its own flag after returning from the callback.
 * Packet mailboxes distinguish callbacks, device work and rescheduling on the same destination IRQ.
 * 코어 간 호출은 레코드 하나를 공유한다. 대상 코어는 콜백이 끝난 뒤 자신의 플래그를 지운다.
 * 패킷 메일박스는 같은 목적지 IRQ에서 콜백, 장치 작업, 재스케줄링을 구분한다. */
#include "kw_internal.h"
#include <kw/kw_ipi.h>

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
static uint32_t call_pending[KW_CFG_NUM_CORES];

#if KW_IPI_PACKETS
#define WAKE_SLOTS 64u
#define WAKE_BATCH 4u

/* Exactly one sleeper per queue. Normal unblock, timeout and abort all unlink the thread under
 * the kernel lock, even if the caller never returns from kw_ipi_sleep(). Retire a slot on wrap.
 * 큐마다 스레드 하나만 잔다. 정상 해제, 만료, 강제 종료는 모두 커널 잠금 아래 스레드를 제거한다.
 * kw_ipi_sleep()에서 돌아오지 않아도 안전하다. 세대를 모두 쓰면 해당 슬롯을 폐기한다. */
static struct sleep_slot {
    kw_list_t queue;
    uint32_t generation;
} slots[WAKE_SLOTS];

static struct wake_counts {
    uint32_t delivered, stale, max_batch;
} counts[KW_CFG_NUM_CORES];

static uint32_t sequence[KW_CFG_NUM_CORES];
static uint32_t call_generation, call_source;

/* Local interrupts masked. Each source owns its sequence counter and the bus supplies the source ID.
 * 로컬 인터럽트를 막고 호출한다. 각 코어가 자기 순번을 관리하며 버스가 송신 코어 번호를 채운다. */
static uint32_t send_packet(uint32_t dst, uint32_t op, uint32_t id, uint32_t generation)
{
    return kw_ipi_hw_send(dst, op, ++sequence[kw_arch_core_id()], id, generation);
}

static int matches(struct kw_ipi_packet packet, uint32_t op, uint32_t core)
{
    return (packet.header & 0xFFFF00FFu) == (op | core << 16) &&
           ((packet.header >> 8) & 0xFFu) < KW_CFG_NUM_CORES;
}

int kw_ipi_sleep(uint32_t ticks)
{
    kw_key_t key;
    uint32_t i;

    if (!ticks)
        return KW_EINVAL;
    if (cannot_wait())
        return KW_EISR;
    key = kw_lock();
    for (i = 0; i < WAKE_SLOTS; i++) {
        struct sleep_slot *slot = &slots[i];
        if (kw_list_empty(&slot->queue) && slot->generation != UINT32_MAX) {
            ++slot->generation;
            kw_current()->wait_opt = 0;
            kw_wait_prepare(&slot->queue, ticks);
            return kw_wait_commit(key);
        }
    }
    kw_unlock(key);
    return KW_ENOSPC;
}

int kw_ipi_sleeping(const kw_thread_t *t)
{
    KW_ASSERT_KLOCK();
    return (uintptr_t)t->waitq - (uintptr_t)slots < sizeof slots;
}

int kw_ipi_token_get(const kw_thread_t *thread, kw_ipi_token_t *token)
{
    kw_key_t key;
    int r = KW_EAGAIN;

    if (!thread || !token)
        return KW_EINVAL;
    key = kw_lock();
    if (thread->state == KW_ST_BLOCKED && kw_ipi_sleeping(thread)) {
        struct sleep_slot *slot = KW_CONTAINER(thread->waitq, struct sleep_slot, queue);
        token->slot = (uint32_t)(slot - slots);
        token->generation = slot->generation;
        r = KW_OK;
    }
    kw_unlock(key);
    return r;
}

int kw_ipi_wake(uint32_t dst, kw_ipi_token_t token)
{
    kw_key_t key;
    uint32_t result;

    if (dst >= KW_CFG_NUM_CORES || token.slot >= WAKE_SLOTS || !token.generation)
        return KW_EINVAL;
    key = kw_arch_irq_save();
    result = send_packet(dst, KW_IPI_OP_WAKE, token.slot, token.generation);
    kw_arch_irq_restore(key);
    if (result == KW_IPI_FULL)
        return KW_EAGAIN;
    if (result == KW_IPI_OFFLINE)
        return KW_ENODEV;
    return result == KW_IPI_SENT ? KW_OK : KW_EINVAL;
}

static int deliver(struct kw_ipi_packet packet, uint32_t core)
{
    struct sleep_slot *slot;
    kw_thread_t *t;

    if (!matches(packet, KW_IPI_OP_WAKE, core) || packet.id >= WAKE_SLOTS)
        return 0;
    slot = &slots[packet.id];
    if (slot->generation != packet.generation)
        return 0;
    t = kw_waitq_first(&slot->queue);
    if (!t || t->waitq != &slot->queue || t->state != KW_ST_BLOCKED)
        return 0;
    kw_unblock(t, KW_OK);
    return 1;
}

/* PendSV with the kernel lock. Re-enabling the level source also covers a concurrent last POP and SEND.
 * 커널 잠금을 잡은 PendSV에서 처리한다. 마지막 POP과 동시에 SEND가 와도 레벨을 다시 켜면 요청이 보인다. */
void kw_ipi_drain(uint32_t core)
{
    struct wake_counts *n = &counts[core];
    uint32_t i;

    KW_ASSERT_KLOCK();
    for (i = 0; i < WAKE_BATCH && (kw_ipi_hw_status() & KW_IPI_HAS_WAKE); i++) {
        if (deliver(kw_ipi_hw_pop(KW_IPI_OP_WAKE), core))
            ++n->delivered;
        else
            ++n->stale;
    }
    if (i > n->max_batch)
        n->max_batch = i;
    kw_cpus[core].ipi_deferred = 0;
#if KW_IPI_LOCAL_TICK
    /* A permanently full FIFO would tail-chain IPI/PendSV forever. After a whole FIFO's
     * worth of work, leave some thread time. Neither fast work nor CALL is masked.
     * 큐가 계속 차면 IPI와 PendSV가 끝없이 이어진다. 큐 한 개 분량을 처리한 뒤 스레드에 시간을 준다.
     * 빠른 요청과 CALL은 계속 처리한다. */
    /* Four packets can also be an isolated burst. Only count batches with a backlog.
     * 정확히 네 건으로 끝난 묶음도 있다. 다음 요청이 이미 있는 경우에만 연속 횟수를 올린다. */
    if (i < WAKE_BATCH || !(kw_ipi_hw_status() & KW_IPI_HAS_WAKE)) {
        kw_cpus[core].ipi_batches = 0;
    } else if (++kw_cpus[core].ipi_batches == 4u) {
        /* The first tick may already be pending at exception return.
         * 예외에서 복귀하기 전에 첫 틱이 이미 대기 중일 수 있다. */
        kw_cpus[core].ipi_batches = 0;
        kw_cpus[core].ipi_throttled = 2;
        return;
    }
#endif
    kw_ipi_hw_mask(0);
}

int kw_ipi_get_stats(uint32_t dst, kw_ipi_stats_t *stats)
{
    kw_key_t key;

    if (dst >= KW_CFG_NUM_CORES || !stats)
        return KW_EINVAL;
    stats->accepted = kw_ipi_hw_stat(dst, 0);
    stats->merged = kw_ipi_hw_stat(dst, 4);
    stats->high_water = kw_ipi_hw_stat(dst, 8);
    stats->full = kw_ipi_hw_stat(dst, 12);
    stats->depth = kw_ipi_hw_stat(dst, 16);
    stats->wakes = kw_ipi_hw_stat(dst, 20);
    stats->calls = kw_ipi_hw_stat(dst, 24);
    stats->assertions = kw_ipi_hw_stat(dst, 28);
    key = kw_lock();
    stats->delivered = counts[dst].delivered;
    stats->stale = counts[dst].stale;
    stats->max_batch = counts[dst].max_batch;
    kw_unlock(key);
    return KW_OK;
}
#endif

void kw_smp_init(void)
{
    uint32_t i;
    for (i = 0; i < KW_CFG_NUM_CORES; i++)
        call_pending[i] = 0;
#if KW_IPI_PACKETS
    for (i = 0; i < WAKE_SLOTS; i++)
        kw_list_init(&slots[i].queue);
    for (i = 0; i < KW_CFG_NUM_CORES; i++) {
        kw_cpus[i].ipi_deferred = 0;
        kw_cpus[i].ipi_batches = 0;
        kw_cpus[i].ipi_throttled = 0;
    }
#endif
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

#if KW_IPI_PACKETS
    uint32_t status = kw_ipi_hw_status();
    uint32_t fast = (status & KW_IPI_HAS_FAST) ? kw_ipi_hw_take_fast() : 0u;

    kw_smp_mb();
    if (fast & (KW_IPI_OFF | KW_IPI_PEND))
        kw_ipi_irq_work(core, fast);
    if (status & KW_IPI_HAS_CALL) {
        struct kw_ipi_packet call = kw_ipi_hw_pop(KW_IPI_OP_CALL);
        uint32_t generation = kw_atomic_get_relaxed(&call_pending[core]);

        kw_smp_mb();
        if (!generation || call.generation != generation || !matches(call, KW_IPI_OP_CALL, core) ||
            call.id != call_source || ((call.header >> 8) & 0xFFu) != call_source)
            kw_fatal_hook(5, NULL);
#else
    if (kw_atomic_get_relaxed(&call_pending[core])) {
        kw_smp_mb();
#endif
        key = kw_arch_irq_save();
        call_fn(call_arg);
        kw_arch_irq_restore(key);
        kw_smp_mb();
        kw_arch_store(&call_pending[core], 0u);
    }
#if KW_IPI_PACKETS
    if ((status & KW_IPI_HAS_WAKE) && !kw_ipi_hw_masked()) {
        kw_ipi_hw_mask(1);
        kw_cpus[core].ipi_deferred = 1;
        fast |= KW_IPI_RESCHED;
    }
    if (fast & KW_IPI_RESCHED)
        kw_arch_pend_switch();
#else
    kw_arch_pend_switch();
#endif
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
#if KW_IPI_PACKETS
    call_source = self;
    if (!++call_generation)
        ++call_generation;      /* zero means completed / 0은 완료를 뜻한다 */
    kw_smp_mb();
#endif
    for (c = 0; c < KW_CFG_NUM_CORES; c++)
        if ((core_mask & (1u << c)) && c != self) {
#if KW_IPI_PACKETS
            /* Only the holder of call_mutex sends CALL. A busy slot would break this invariant.
             * call_mutex 소유자만 CALL을 보낸다. 여기서 슬롯이 차 있으면 이 규칙이 깨진 것이다. */
            kw_arch_store(&call_pending[c], call_generation);
            if (send_packet(c, KW_IPI_OP_CALL, self, call_generation) != KW_IPI_SENT)
                kw_fatal_hook(5, NULL);
#else
            kw_arch_store(&call_pending[c], 1u);
            kw_smp_mb();
            kw_arch_ipi(c);
#endif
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
    kw_smp_mb();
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

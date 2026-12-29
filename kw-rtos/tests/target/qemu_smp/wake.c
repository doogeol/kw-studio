/* Test real sleep lifetimes, including reuse of the very same thread object and stack.
 * 같은 스레드 객체와 스택을 재사용하면서 실제 수면의 수명을 검사한다. */
#include "../kernel/test_image.h"
#include <kw/kw_ipi.h>

#define MUST(c) do { if (!(c)) finish(__LINE__); } while (0)
#define RX 7u
#define BURST 32u
#define FIFO_MASK (*(volatile uint32_t *)0x40001044u)

static kw_thread_t control, sleeper, peer[16], target[16];
static uint32_t control_stack[256], sleep_stack[160], peer_stack[16][144], target_stack[16][128];
static kw_sem_t done, run_rx;
static kw_ipi_token_t tokens[16];
static kw_atomic_t ready;
KW_USED uint32_t accepted, delivered, stale, served;

FATAL_ENDS_THE_RUN

static kw_ipi_token_t token(const kw_thread_t *thread)
{
    kw_ipi_token_t t;
    int r;
    while ((r = kw_ipi_token_get(thread, &t)) == KW_EAGAIN)
        kw_arch_cpu_relax();
    MUST(r == KW_OK);
    return t;
}

static void sleep_once(void *arg)
{
    uint32_t timeout = (uint32_t)(uintptr_t)arg;
    int result = kw_ipi_sleep(timeout);
    MUST(result == (timeout == KW_FOREVER ? KW_OK : KW_ETIMEOUT));
    if (result == KW_OK)
        served = kw_core_id();
}

static void create(uint32_t timeout)
{
    MUST(kw_thread_create(&sleeper, "sleep", sleep_once, (void *)(uintptr_t)timeout, sleep_stack,
                          sizeof sleep_stack, 2, KW_CORE(5)) == KW_OK);
}

static void mask(void *arg)
{
    MUST(kw_arch_core_id() == RX);
    FIFO_MASK = (uint32_t)(uintptr_t)arg;
}

static void check_full(void *arg)
{
    (void)arg;
    MUST(FIFO_MASK && (*(volatile uint32_t *)0x40001028u & 4u));
    MUST(kw_ipi_sleep(1) == KW_EISR);
}

static void receiver(void *arg)
{
    (void)arg;
    MUST(kw_sem_take(&run_rx, KW_FOREVER) == KW_OK);
    MUST(kw_core_id() == RX);
    MUST(kw_sem_give(&done) == KW_OK);
}

static void wait_on_rx(void *arg)
{
    (void)arg;
    MUST(kw_ipi_sleep(KW_FOREVER) == KW_OK);
    MUST(kw_core_id() == RX);
}

static void flood(void *arg)
{
    uint32_t i, cpu = (uint32_t)(uintptr_t)arg;
    int r;
    MUST(kw_core_id() == cpu);
    (void)kw_atomic_inc(&ready);
    while (kw_atomic_get(&ready) != 15u)
        kw_arch_cpu_relax();
    for (i = 0; i < BURST; i++) {
        do {
            r = kw_ipi_wake(RX, tokens[cpu]);
            if (r == KW_EAGAIN)
                kw_thread_sleep(1);
        } while (r == KW_EAGAIN);
        MUST(r == KW_OK);
    }
    MUST(kw_sem_give(&done) == KW_OK);
}

static void drain(uint32_t total, uint32_t good)
{
    kw_ipi_stats_t stats;
    do {
        MUST(kw_ipi_get_stats(RX, &stats) == KW_OK);
    } while (stats.depth || stats.delivered + stats.stale < total);
    MUST(stats.wakes == total && stats.delivered == good && stats.stale == total - good);
    MUST(stats.high_water == 16u && stats.full >= 1u && stats.max_batch <= 4u);
    accepted = stats.wakes;
    delivered = stats.delivered;
    stale = stats.stale;
}

static void run(void *arg)
{
    kw_ipi_token_t timed, aborted, sync, live;
    kw_ipi_stats_t stats;
    uint32_t i;

    (void)arg;
    while (kw_cores_online() != 0xFFFFu)
        kw_arch_cpu_relax();
    MUST(kw_ipi_sleep(0) == KW_EINVAL);
    MUST(kw_ipi_token_get(NULL, &timed) == KW_EINVAL);
    MUST(kw_ipi_wake(16, (kw_ipi_token_t){0, 1}) == KW_EINVAL);
    MUST(kw_ipi_wake(0, (kw_ipi_token_t){0, 0}) == KW_EINVAL);
    MUST(kw_ipi_get_stats(16, &stats) == KW_EINVAL);
    MUST(kw_smp_call(KW_CORE(RX), mask, (void *)1) == KW_OK);

    /* Keep the actual old packets in hardware until a different wait owns the slot.
     * 다른 수면이 슬롯을 넘겨받을 때까지 실제 패킷을 하드웨어에 남겨 둔다. */
    create(10000);
    timed = token(&sleeper);
    MUST(kw_ipi_wake(RX, timed) == KW_OK);
    kw_tick_advance(10000);
    MUST(kw_thread_join(&sleeper, KW_FOREVER) == KW_OK);
    create(KW_FOREVER);
    aborted = token(&sleeper);
    MUST(kw_ipi_wake(RX, aborted) == KW_OK);
    MUST(kw_thread_abort(&sleeper) == KW_OK);
    MUST(kw_thread_join(&sleeper, KW_FOREVER) == KW_OK);
    create(KW_FOREVER);
    sync = token(&sleeper);
    MUST(kw_ipi_wake(RX, sync) == KW_OK);
    MUST(kw_thread_wakeup(&sleeper) == KW_OK);
    MUST(kw_thread_join(&sleeper, KW_FOREVER) == KW_OK);
    MUST(served == 5u);
    create(KW_FOREVER);
    live = token(&sleeper);
    MUST(timed.slot == live.slot && aborted.slot == live.slot && sync.slot == live.slot);
    MUST(timed.generation < aborted.generation && aborted.generation < sync.generation &&
         sync.generation < live.generation);
    MUST(kw_thread_set_affinity(&sleeper, KW_CORE(13)) == KW_OK);
    for (i = 3; i < 16; i++)
        MUST(kw_ipi_wake(RX, timed) == KW_OK);
    MUST(kw_ipi_wake(RX, live) == KW_EAGAIN);
    MUST(kw_smp_call(KW_CORE(RX), check_full, NULL) == KW_OK);
    MUST(kw_sem_give(&run_rx) == KW_OK);
    MUST(kw_sem_take(&done, KW_FOREVER) == KW_OK);  /* RESCHED went through / 재스케줄링 성공 */
    MUST(kw_ipi_get_stats(RX, &stats) == KW_OK && stats.depth == 16 && !stats.delivered);
    MUST(kw_smp_call(KW_CORE(RX), mask, NULL) == KW_OK);
    drain(16, 0);
    MUST(kw_thread_join(&sleeper, KW_NO_WAIT) == KW_EAGAIN);
    MUST(kw_ipi_wake(RX, live) == KW_OK);
    MUST(kw_ipi_wake(RX, live) == KW_OK);
    MUST(kw_thread_join(&sleeper, KW_FOREVER) == KW_OK);
    MUST(served == 13u);
    drain(18, 1);
    MUST(kw_thread_join(&peer[RX], KW_FOREVER) == KW_OK);
    /* All 15 sources race on one mailbox. Each targets a different sleeper on RX, 32 times.
     * Exactly one packet per source must wake a thread, even if RX is still draining duplicates.
     * 15개 코어가 수신함 하나에 각각 다른 수면을 지정해 32회씩 보낸다. 중복을 처리하는 중에도
     * 송신 코어마다 정확히 한 건만 수신 코어의 스레드를 깨워야 한다. */
    for (i = 0; i < 16u; i++)
        if (i != RX) {
            MUST(kw_thread_create(&target[i], "target", wait_on_rx, NULL, target_stack[i],
                                  sizeof target_stack[i], 2, KW_CORE(RX)) == KW_OK);
            tokens[i] = token(&target[i]);
        }
    for (i = 0; i < 16u; i++)
        if (i != RX)
            MUST(kw_thread_create(&peer[i], "flood", flood, (void *)(uintptr_t)i, peer_stack[i],
                                  sizeof peer_stack[i], 2, KW_CORE(i)) == KW_OK);
    for (i = 0; i < 15u; i++)
        MUST(kw_sem_take(&done, KW_FOREVER) == KW_OK);
    drain(18 + 15 * BURST, 16);
    for (i = 0; i < 16u; i++)
        if (i != RX)
            MUST(kw_thread_join(&target[i], KW_FOREVER) == KW_OK);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&done, 0, 0);
    kw_sem_init(&run_rx, 0, 0);
    MUST(kw_ipi_wake(RX, (kw_ipi_token_t){0, 1}) == KW_ENODEV);
    MUST(kw_thread_create(&control, "control", run, NULL, control_stack, sizeof control_stack, 1, KW_CORE(0)) == KW_OK);
    MUST(kw_thread_create(&peer[RX], "receiver", receiver, NULL, peer_stack[RX],
                          sizeof peer_stack[RX], 2, KW_CORE(RX)) == KW_OK);
    MUST(kw_arch_start_secondaries() == 0xFFFFu);
    kw_kernel_start();
    return 0;
}

/* Same sender and receiver. Four blocks of 256 in ABBA order.
 * Inspect the blocked state under the kernel lock.
 * 같은 두 코어에서 세마포어와 패킷을 비교한다. 수신측의 대기는 잠금 아래에서 확인한다. */
#include "../kernel/test_image.h"
#include <kw/kw_ipi.h>
#define MUST(c) do { if (!(c)) finish(__LINE__); } while (0)
#define RX 7u
#define N 256u
static kw_thread_t control, worker;
static uint32_t main_stack[224], stack[192], completed;
static kw_sem_t signal;
KW_USED uint32_t samples[4 * N], delivered, stale, full, count;
KW_USED uint32_t expired;
FATAL_ENDS_THE_RUN

static int packet(uint32_t i)
{
    return i >= N && i < 3 * N;
}

static void waiter(void *arg)
{
    (void)arg;
    for (uint32_t i = 0; i < 4 * N; ++i) {
        int r = packet(i) ? kw_ipi_sleep(KW_MS(1000)) : kw_sem_take(&signal, KW_MS(1000));
        if (r == KW_ETIMEOUT)
            expired++;
        MUST(r == KW_OK);
        kw_arch_store(&completed, i + 1);
    }
}

static void run(void *arg)
{
    kw_ipi_token_t token;
    kw_ipi_stats_t s;
    (void)arg;
    while (kw_cores_online() != 0xFFFFu)
        kw_arch_cpu_relax();
    kw_thread_sleep(3);
    for (uint32_t i = 0; i < 4 * N; ++i) {
        int sleeping;
        do {
            kw_key_t k = kw_lock();
            sleeping = worker.state == KW_ST_BLOCKED && worker.cpu == KW_CPU_NONE;
            kw_unlock(k);
        } while (!sleeping);
        if (packet(i))
            MUST(kw_ipi_token_get(&worker, &token) == KW_OK);
        uint32_t t = (uint32_t)kw_time_us();
        int r = packet(i) ? kw_ipi_wake(RX, token) : kw_sem_give(&signal);
        MUST(r == KW_OK);
        while (kw_arch_load(&completed) != i + 1)
            kw_arch_cpu_relax();
        samples[i] = (uint32_t)kw_time_us() - t;
    }
    MUST(kw_thread_join(&worker, KW_FOREVER) == KW_OK);
    MUST(kw_ipi_get_stats(RX, &s) == KW_OK && !s.depth && s.wakes == 2 * N);
    delivered = s.delivered;
    stale = s.stale;
    full = s.full;
    count = completed;
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&signal, 0, 1);
    MUST(kw_thread_create(&worker, "w", waiter, NULL, stack, sizeof stack, 2, KW_CORE(RX)) == KW_OK);
    MUST(kw_thread_create(&control, "measure", run, NULL, main_stack, sizeof main_stack, 2, KW_CORE(0)) == KW_OK);
    MUST(kw_arch_start_secondaries() == 0xFFFFu);
    kw_kernel_start();
    return 0;
}

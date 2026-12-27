/* doc/kernel/interrupts.md: data shared with an interrupt handler; a function on every core.
 * doc/kernel/interrupts.md의 예제다. 인터럽트 핸들러와 데이터를 공유하고 모든 코어에서 함수를 실행한다. */
#include "doc_snip.h"
#include <kw/kw_atomic.h>

/* doc:begin spin */
static struct {
    kw_spinlock_t lock;                             /* all zero: free / 모두 0이면 비어 있다. */
    uint32_t bytes, errors;                         /* belong together: never seen half changed
                                                     * 함께 바뀌므로 일부만 바뀐 상태가 보이지 않는다. */
} rx;

static void rx_isr(void *arg)                       /* interrupt handler, on any core
                                                     * 어느 코어에서든 실행할 수 있는 인터럽트 핸들러 */
{
    uint32_t key = kw_spin_lock(&rx.lock);

    rx.bytes += *(const uint32_t *)arg;
    rx.errors++;
    kw_spin_unlock(&rx.lock, key);
}

static void report(void)                            /* thread / 스레드 */
{
    uint32_t key = kw_spin_lock(&rx.lock), bytes = rx.bytes, errors = rx.errors;

    kw_spin_unlock(&rx.lock, key);                  /* a few instructions, then the long part
                                                     * 명령 몇 개를 실행한 뒤 오래 걸리는 부분을 처리한다. */
    doc_print("%u bytes, %u errors\n", bytes, errors);
}
/* doc:end spin */

/* doc:begin call */
static kw_atomic_t cores_done;

static void set_up_core(void *arg)                  /* interrupts are masked: short, never waits
                                                     * 인터럽트가 마스킹돼 있다. 짧게 끝내고 절대 대기하지 않는다. */
{
    (void)arg;
    (void)kw_atomic_or(&cores_done, KW_CORE(kw_core_id()));
}

static void on_every_core(void)
{
    (void)kw_smp_call(KW_AFFINITY_ANY, set_up_core, NULL);      /* returns when all of them are done / 모두 끝나면 반환한다. */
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

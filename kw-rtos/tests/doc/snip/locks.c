/* doc/locks/kernel-lock.md: which calls take the kernel lock. Built with KW_CFG_LOCK_STATS=1 for one core.
 * doc/locks/kernel-lock.md의 예제다. 어떤 호출이 커널 잠금을 잡는지 본다. 코어 하나에 KW_CFG_LOCK_STATS=1로 빌드한다. */
#include "doc_snip.h"

/* doc:begin count */
extern uint32_t kw_lock_stat;                       /* kernel/kw_internal.h: times the kernel lock was taken
                                                     * kernel/kw_internal.h의 커널 잠금 획득 횟수 */

#define COUNT(what, call) do { \
        uint32_t key_ = kw_irq_lock(), before_ = kw_lock_stat, n_; \
        (void)(call);                               /* masked: no tick in between / 마스킹돼 있어 중간에 틱이 끼지 않는다. */ \
        n_ = kw_lock_stat - before_; \
        kw_irq_unlock(key_); \
        doc_print("%-28s %u\n", what, n_); \
    } while (0)
/* doc:end count */

static kw_sem_t sem;
static kw_mutex_t mutex;
static kw_msgq_t queue;
static uint32_t queue_buf[2], item;
static kw_thread_t waiter;
static uint32_t waiter_stack[192] __attribute__((aligned(8)));

static void waiter_main(void *arg) { (void)arg; (void)kw_sem_take(&sem, KW_FOREVER); }

void doc_main(void)
{
    kw_sem_init(&sem, 0, 0);
    kw_mutex_init(&mutex);
    kw_msgq_init(&queue, queue_buf, sizeof queue_buf[0], 2);
    COUNT("give, nobody waits", kw_sem_give(&sem));
    COUNT("take, a token is there", kw_sem_take(&sem, KW_FOREVER));
    COUNT("lock, free", kw_mutex_lock(&mutex, KW_FOREVER));
    COUNT("unlock, nobody waits", kw_mutex_unlock(&mutex));
    COUNT("send, there is room", kw_msgq_send(&queue, &item, KW_FOREVER));
    COUNT("receive, an item is there", kw_msgq_recv(&queue, &item, KW_FOREVER));
    COUNT("kw_tick_get()", kw_tick_get());
    (void)kw_thread_create(&waiter, "waiter", waiter_main, NULL, waiter_stack, sizeof waiter_stack, 5, KW_AFFINITY_ANY);
    while (kw_thread_state(&waiter) != KW_THREAD_BLOCKED)
        (void)kw_thread_sleep(1);
    COUNT("give, a thread waits", kw_sem_give(&sem));
    (void)kw_thread_join(&waiter, KW_FOREVER);
}

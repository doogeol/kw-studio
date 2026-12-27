/* doc/kernel/errors.md: what a call answers where it may not wait.
 * doc/kernel/errors.md의 예제다. 대기할 수 없는 곳에서 호출하면 어떤 값이 돌아오는지 보여 준다. */
#include "doc_snip.h"

static kw_sem_t empty;

/* doc:begin codes */
static void codes(void)
{
    static kw_spinlock_t lock;
    uint32_t key;
    int r;

    doc_print("KW_NO_WAIT:       %d\n", kw_sem_take(&empty, KW_NO_WAIT));       /* KW_EAGAIN / KW_EAGAIN 반환 */
    doc_print("after 5 ms:       %d\n", kw_sem_take(&empty, KW_MS(5)));         /* KW_ETIMEOUT / KW_ETIMEOUT 반환 */
    key = kw_spin_lock(&lock);                      /* interrupts are masked: nobody may wait here
                                                     * 인터럽트를 마스킹한 상태라 여기서는 아무도 대기하면 안 된다. */
    r = kw_sem_take(&empty, KW_MS(5));
    kw_spin_unlock(&lock, key);
    doc_print("under a spinlock: %d\n", r);                                     /* KW_EISR, and nothing has changed
         * KW_EISR을 반환하며 바뀐 것은 없다. */
}
/* doc:end codes */

void doc_main(void)
{
    kw_sem_init(&empty, 0, 1);
    codes();
}

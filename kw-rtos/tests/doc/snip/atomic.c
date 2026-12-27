/* doc/locks/atomic.md: counters and flags without a lock of their own.
 * doc/locks/atomic.md의 예제다. 카운터와 플래그에 별도 잠금을 두지 않는다. */
#include "doc_snip.h"
#include <kw/kw_atomic.h>

/* doc:begin count */
static kw_atomic_t events;                          /* only kw_atomic_ functions write it while it is shared
                                                     * 공유하는 동안에는 kw_atomic_ 계열 함수만 쓴다. */

static void count_1000(void *arg)
{
    (void)arg;
    for (int i = 0; i < 1000; i++)
        (void)kw_atomic_inc(&events);
}
/* doc:end count */

/* doc:begin once */
static kw_atomic_t opened;

static int open_once(void)
{
    return kw_atomic_cas(&opened, 0, 1) ? KW_OK : KW_EBUSY;     /* exactly one caller gets KW_OK
                                                                 * 호출자 중 정확히 한 명만 KW_OK를 받는다. */
}
/* doc:end once */

static kw_thread_t t[2];
static uint32_t stacks[2][192] __attribute__((aligned(8)));

void doc_main(void)
{
    for (int i = 0; i < 2; i++)
        (void)kw_thread_create(&t[i], "count", count_1000, NULL, stacks[i], sizeof stacks[i], 4, KW_AFFINITY_ANY);
    for (int i = 0; i < 2; i++)
        (void)kw_thread_join(&t[i], KW_FOREVER);
    doc_print("%u events\n", kw_atomic_get(&events));
    int first = open_once();

    doc_print("first %d, second %d\n", first, open_once());
}

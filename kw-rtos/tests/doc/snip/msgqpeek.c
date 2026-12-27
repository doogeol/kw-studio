/* doc/kernel/msgq.md: look at the oldest item without taking it; throw everything away.
 * doc/kernel/msgq.md의 예제다. 가장 오래된 항목을 꺼내지 않고 조회한 뒤 모두 버린다. */
#include "doc_snip.h"

static kw_msgq_t jobs;
static uint32_t jobs_buf[2];
static kw_thread_t sender;
static uint32_t sender_stack[192] __attribute__((aligned(8)));
static int sender_result;

static void sender_main(void *arg)
{
    (void)arg;
    for (uint32_t job = 1; job <= 3; job++)
        sender_result = kw_msgq_send(&jobs, &job, KW_FOREVER);     /* the third one waits: there is room for two
             * 두 개만 들어가므로 세 번째는 기다린다. */
}

void doc_main(void)
{
    uint32_t job;

    kw_msgq_init(&jobs, jobs_buf, sizeof jobs_buf[0], 2);
    (void)kw_thread_create(&sender, "sender", sender_main, NULL, sender_stack, sizeof sender_stack, 2, KW_AFFINITY_ANY);
    while (kw_thread_state(&sender) != KW_THREAD_BLOCKED)
        (void)kw_thread_sleep(1);
    /* doc:begin peek */
    if (kw_msgq_peek(&jobs, &job) == KW_OK)
        doc_print("next is %u, still %u in the queue\n", job, kw_msgq_count(&jobs));
    kw_msgq_purge(&jobs);                           /* drops the two; the sender that waited for room gets KW_EAGAIN
                                                     * 두 항목을 버린다. 공간을 기다리던 송신자는 KW_EAGAIN을 받는다. */
    (void)kw_thread_join(&sender, KW_FOREVER);
    doc_print("%u in the queue, the sender got %d\n", kw_msgq_count(&jobs), sender_result);
    /* doc:end peek */
}

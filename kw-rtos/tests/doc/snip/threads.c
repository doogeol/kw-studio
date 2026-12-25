/* doc/kernel/threads.md: create a thread, look at it, wait for its end. */
#include "doc_snip.h"

/* doc:begin objects */
struct job {
    uint32_t from, to, sum;
};
static kw_thread_t adder;                                   /* control block: belongs to the kernel until the join */
static uint32_t adder_stack[192] __attribute__((aligned(8)));
static kw_sem_t go;
/* doc:end objects */

/* doc:begin entry */
static void adder_main(void *arg)
{
    struct job *j = arg;

    (void)kw_sem_take(&go, KW_FOREVER);
    for (uint32_t i = j->from; i <= j->to; i++)
        j->sum += i;
}                                                           /* returning ends the thread */
/* doc:end entry */

void doc_main(void)
{
    static struct job j = { 1, 100, 0 };
    kw_thread_info_t info;

    kw_sem_init(&go, 0, 1);
    /* doc:begin create */
    if (kw_thread_create(&adder, "adder", adder_main, &j, adder_stack, sizeof adder_stack,
                         2, KW_AFFINITY_ANY) != KW_OK)
        return;                                             /* bad argument: the only error there is */
    /* doc:end create */

    /* doc:begin info */
    while (kw_thread_state(&adder) != KW_THREAD_BLOCKED)    /* until it waits for the semaphore */
        (void)kw_thread_sleep(1);
    (void)kw_thread_get_info(&adder, &info);
    doc_print("%s: priority %u, state %u, stack %u bytes\n", info.name, info.prio, info.state, info.stack_size);
    /* doc:end info */

    /* doc:begin join */
    (void)kw_sem_give(&go);
    (void)kw_thread_join(&adder, KW_FOREVER);               /* from here on stack and control block are free again */
    doc_print("sum %u, state %u\n", j.sum, kw_thread_state(&adder));
    /* doc:end join */
}

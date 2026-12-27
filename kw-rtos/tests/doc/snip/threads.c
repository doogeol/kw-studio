/* doc/kernel/threads.md: create a thread, look at it, wait for its end.
 * doc/kernel/threads.md의 예제다. 스레드를 만들고 상태를 확인한 뒤 종료를 기다린다. */
#include "doc_snip.h"

/* doc:begin objects */
struct job {
    uint32_t from, to, sum;
};
static kw_thread_t adder;                                   /* control block: belongs to the kernel until the join
                                                             * 제어 블록은 join할 때까지 커널이 소유한다. */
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
}                                                           /* returning ends the thread / 반환하면 스레드가 끝난다. */
/* doc:end entry */

void doc_main(void)
{
    static struct job j = { 1, 100, 0 };
    kw_thread_info_t info;

    kw_sem_init(&go, 0, 1);
    /* doc:begin create */
    if (kw_thread_create(&adder, "adder", adder_main, &j, adder_stack, sizeof adder_stack,
                         2, KW_AFFINITY_ANY) != KW_OK)
        return;                                             /* bad argument: the only error there is
                                                             * 가능한 오류는 잘못된 인수뿐이다. */
    /* doc:end create */

    /* doc:begin info */
    while (kw_thread_state(&adder) != KW_THREAD_BLOCKED)    /* until it waits for the semaphore / 세마포어를 기다리기 전까지 */
        (void)kw_thread_sleep(1);
    (void)kw_thread_get_info(&adder, &info);
    doc_print("%s: priority %u, state %u, stack %u bytes\n", info.name, info.prio, info.state, info.stack_size);
    /* doc:end info */

    /* doc:begin join */
    (void)kw_sem_give(&go);
    (void)kw_thread_join(&adder, KW_FOREVER);               /* from here on stack and control block are free again
                                                             * 여기부터 스택과 제어 블록을 다시 쓸 수 있다. */
    doc_print("sum %u, state %u\n", j.sum, kw_thread_state(&adder));
    /* doc:end join */
}

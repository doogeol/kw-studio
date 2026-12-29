/* doc/kernel/scheduler-smp.md: who runs first, and on which core.
 * doc/kernel/scheduler-smp.md의 예제다. 누가 어느 코어에서 먼저 실행되는지 본다. */
#include "doc_snip.h"

static kw_thread_t t[3];
static uint32_t stacks[3][192] __attribute__((aligned(8)));

/* doc:begin order */
static void say(void *name)
{
    /* Both peers are on core 0. Keep the test console line intact across a tick.
     * 두 스레드는 모두 코어 0에 있다. 중간에 틱이 와도 한 줄을 끝까지 쓴다. */
    kw_sched_lock();
    doc_print("%s runs\n", (const char *)name);
    kw_sched_unlock();
}

static void order(void)
{
    kw_thread_migrate(NULL, 0);                             /* all of this happens on core 0
                                                             * 이 과정은 모두 코어 0에서 진행된다. */
    (void)kw_thread_set_priority(kw_thread_self(), 0);      /* nobody preempts us while we create them
                                                             * 만드는 동안 다른 스레드가 선점하지 않는다. */
    (void)kw_thread_create(&t[0], "c", say, "c (priority 5)", stacks[0], sizeof stacks[0], 5, KW_CORE(0));
    (void)kw_thread_create(&t[1], "a", say, "a (priority 2)", stacks[1], sizeof stacks[1], 2, KW_CORE(0));
    (void)kw_thread_create(&t[2], "b", say, "b (priority 2)", stacks[2], sizeof stacks[2], 2, KW_CORE(0));
    for (int i = 0; i < 3; i++)
        (void)kw_thread_join(&t[i], KW_FOREVER);            /* we wait, so core 0 takes the most urgent thread
                                                             * 우리가 대기하므로 코어 0이 우선순위가 가장 높은 스레드를
                                                             * 선택한다. */
}
/* doc:end order */

/* doc:begin move */
static void move(void)
{
    uint32_t online = kw_cores_online(), last = 0;

    while (last + 1u < 32u && (online >> (last + 1u)) != 0u)
        last++;                                             /* the highest core that schedules
                                                             * 스케줄링하는 코어 중 번호가 가장 큰 코어 */
    (void)kw_thread_migrate(NULL, last);                    /* returns on that core / 그 코어에서 반환한다. */
    doc_print("on the last core: %s\n", kw_core_id() == last ? "yes" : "no");
    (void)kw_thread_set_affinity(NULL, KW_AFFINITY_ANY);    /* choose a new home from all cores
                                                             * 전체 코어 중 하나를 다시 배정한다. */
}
/* doc:end move */

void doc_main(void)
{
    order();
    move();
}

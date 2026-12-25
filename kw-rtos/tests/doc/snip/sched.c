/* doc/kernel/scheduler-smp.md: who runs first, and on which core. */
#include "doc_snip.h"

static kw_thread_t t[3];
static uint32_t stacks[3][192] __attribute__((aligned(8)));

/* doc:begin order */
static void say(void *name)
{
    doc_print("%s runs\n", (const char *)name);
}

static void order(void)
{
    kw_thread_migrate(NULL, 0);                             /* all of this happens on core 0 */
    (void)kw_thread_set_priority(kw_thread_self(), 0);      /* nobody preempts us while we create them */
    (void)kw_thread_create(&t[0], "c", say, "c (priority 5)", stacks[0], sizeof stacks[0], 5, KW_CORE(0));
    (void)kw_thread_create(&t[1], "a", say, "a (priority 2)", stacks[1], sizeof stacks[1], 2, KW_CORE(0));
    (void)kw_thread_create(&t[2], "b", say, "b (priority 2)", stacks[2], sizeof stacks[2], 2, KW_CORE(0));
    for (int i = 0; i < 3; i++)
        (void)kw_thread_join(&t[i], KW_FOREVER);            /* we wait, so core 0 takes the most urgent thread */
}
/* doc:end order */

/* doc:begin move */
static void move(void)
{
    uint32_t online = kw_cores_online(), last = 0;

    while (last + 1u < 32u && (online >> (last + 1u)) != 0u)
        last++;                                             /* the highest core that schedules */
    (void)kw_thread_migrate(NULL, last);                    /* returns on that core */
    doc_print("on the last core: %s\n", kw_core_id() == last ? "yes" : "no");
    (void)kw_thread_set_affinity(NULL, KW_AFFINITY_ANY);    /* from now on any core again */
}
/* doc:end move */

void doc_main(void)
{
    order();
    move();
}

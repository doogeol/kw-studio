/* doc/kernel/threads.md: how much of their stacks the threads have used so far. */
#include <string.h>
#include "doc_snip.h"

static kw_sem_t done, end;
static kw_thread_t parser, blinker;
static uint32_t parser_stack[512] __attribute__((aligned(8))), blinker_stack[512] __attribute__((aligned(8)));

static __attribute__((noinline)) void deep(uint32_t bytes)      /* touches that much of the stack */
{
    volatile uint8_t line[bytes];

    line[0] = line[bytes - 1u] = 1;
    memset((void *)(uintptr_t)line, 1, bytes);
}

static void worker_main(void *arg)
{
    deep((uint32_t)(uintptr_t)arg);
    (void)kw_sem_give(&done);
    (void)kw_sem_take(&end, KW_FOREVER);
}

/* doc:begin check */
#define THREADS 12
static void check_stacks(void)                      /* after the firmware has done everything it can do */
{
    static kw_thread_info_t all[THREADS];           /* static: a big array does not belong on a stack */
    uint32_t n = kw_thread_list(all, THREADS);

    for (uint32_t i = 0; i < n; i++)
        if (all[i].stack_unused < all[i].stack_size / 4u)
            doc_print("%s: less than a quarter of %u bytes was never used\n", all[i].name, all[i].stack_size);
}
/* doc:end check */

void doc_main(void)
{
    kw_sem_init(&done, 0, 2);
    kw_sem_init(&end, 0, 2);
    (void)kw_thread_create(&parser, "parser", worker_main, (void *)1600, parser_stack, sizeof parser_stack, 2, KW_AFFINITY_ANY);
    (void)kw_thread_create(&blinker, "blinker", worker_main, (void *)100, blinker_stack, sizeof blinker_stack, 2, KW_AFFINITY_ANY);
    (void)kw_sem_take(&done, KW_FOREVER);
    (void)kw_sem_take(&done, KW_FOREVER);
    check_stacks();
    (void)kw_sem_give(&end);
    (void)kw_sem_give(&end);
    (void)kw_thread_join(&parser, KW_FOREVER);
    (void)kw_thread_join(&blinker, KW_FOREVER);
}

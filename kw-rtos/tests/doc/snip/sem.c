/* doc/kernel/sem.md: an interrupt handler hands its work to a thread. */
#include "doc_snip.h"

/* doc:begin objects */
static kw_sem_t ready;                          /* tokens: blocks that the handler has filled */
static uint32_t blocks[4], head;
static kw_thread_t worker;
static uint32_t worker_stack[256] __attribute__((aligned(8)));
/* doc:end objects */

/* doc:begin handler */
static void dma_done(void *arg)                 /* interrupt handler: never waits */
{
    blocks[head++ % 4u] = *(const uint32_t *)arg;
    (void)kw_sem_give(&ready);                  /* wakes the worker, or adds a token */
}
/* doc:end handler */

/* doc:begin worker */
static void worker_main(void *arg)
{
    uint32_t tail = 0;

    (void)arg;
    while (kw_sem_take(&ready, KW_MS(100)) == KW_OK) {      /* sleeps until there is a token */
        doc_print("block %u: %u\n", tail, blocks[tail % 4u]);
        tail++;
    }
    doc_print("no block for 100 ms\n");                     /* KW_ETIMEOUT */
}
/* doc:end worker */

void doc_main(void)
{
    static const uint32_t samples[3] = { 11, 22, 33 };
    uint32_t i;

    /* doc:begin start */
    kw_sem_init(&ready, 0, 4);                  /* empty at first, at most 4 tokens */
    (void)kw_thread_create(&worker, "worker", worker_main, NULL, worker_stack, sizeof worker_stack, 2, KW_AFFINITY_ANY);
    /* doc:end start */
    for (i = 0; i < 3; i++)
        doc_interrupt(dma_done, (void *)(uintptr_t)&samples[i]);
    (void)kw_thread_join(&worker, KW_FOREVER);
}

/* doc/kernel/sem.md: an interrupt handler hands its work to a thread.
 * doc/kernel/sem.md의 예제다. 인터럽트 핸들러가 작업을 스레드에 넘긴다. */
#include "doc_snip.h"

/* doc:begin objects */
static kw_sem_t ready;                          /* tokens: blocks that the handler has filled
                                                 * 토큰은 핸들러가 채운 블록을 나타낸다. */
static uint32_t blocks[4], head;
static kw_thread_t worker;
static uint32_t worker_stack[256] __attribute__((aligned(8)));
/* doc:end objects */

/* doc:begin handler */
static void dma_done(void *arg)                 /* interrupt handler: never waits / 인터럽트 핸들러는 절대 기다리지 않는다. */
{
    blocks[head++ % 4u] = *(const uint32_t *)arg;
    (void)kw_sem_give(&ready);                  /* wakes the worker, or adds a token
                                                 * 작업 스레드를 깨우거나 토큰 하나를 추가한다. */
}
/* doc:end handler */

/* doc:begin worker */
static void worker_main(void *arg)
{
    uint32_t tail = 0;

    (void)arg;
    while (kw_sem_take(&ready, KW_MS(100)) == KW_OK) {      /* sleeps until there is a token / 토큰이 생길 때까지 잠든다. */
        doc_print("block %u: %u\n", tail, blocks[tail % 4u]);
        tail++;
    }
    doc_print("no block for 100 ms\n");                     /* KW_ETIMEOUT / KW_ETIMEOUT 반환 */
}
/* doc:end worker */

void doc_main(void)
{
    static const uint32_t samples[3] = { 11, 22, 33 };
    uint32_t i;

    /* doc:begin start */
    kw_sem_init(&ready, 0, 4);                  /* empty at first, at most 4 tokens / 처음에는 비어 있고 토큰은 최대 4개다. */
    (void)kw_thread_create(&worker, "worker", worker_main, NULL, worker_stack, sizeof worker_stack, 2, KW_AFFINITY_ANY);
    /* doc:end start */
    for (i = 0; i < 3; i++)
        doc_interrupt(dma_done, (void *)(uintptr_t)&samples[i]);
    (void)kw_thread_join(&worker, KW_FOREVER);
}

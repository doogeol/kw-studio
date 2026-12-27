/* doc/kernel/memory.md: blocks of one size, blocks of any size.
 * doc/kernel/memory.md의 예제다. 크기가 같은 블록과 임의 크기의 블록을 다룬다. */
#include "doc_snip.h"

/* doc:begin pool */
#define BLOCKS 3
static kw_pool_t frames;
static void *frames_mem[BLOCKS][64 / sizeof(void *)];       /* 64 bytes each, aligned for a pointer
                                                             * 각각 64바이트이며 포인터에 맞게 정렬한다. */

static void pool(void)
{
    void *f[BLOCKS + 1];

    (void)kw_pool_init(&frames, frames_mem, sizeof frames_mem[0], BLOCKS);
    for (int i = 0; i < BLOCKS + 1; i++)
        f[i] = kw_pool_alloc(&frames);                      /* never waits, also in an interrupt handler
                                                             * 대기하지 않아 인터럽트 핸들러에서도 쓸 수 있다. */
    doc_print("the fourth of three: %s\n", f[BLOCKS] == NULL ? "NULL" : "a block");
    for (int i = 0; i < BLOCKS; i++)
        kw_pool_free(&frames, f[i]);
    doc_print("free again: %u\n", frames.nfree);
}
/* doc:end pool */

/* doc:begin heap */
static kw_heap_t heap;
static uint32_t heap_mem[128] __attribute__((aligned(8)));  /* 512 bytes: 16 for the area, 8 for every block
                                                             * 512바이트 중 영역 관리에 16바이트, 각 블록에 8바이트를 쓴다. */

static void any_size(void)
{
    void *a, *b;

    (void)kw_heap_init(&heap, heap_mem, sizeof heap_mem);
    a = kw_heap_alloc(&heap, 300, KW_NO_WAIT);
    b = kw_heap_alloc(&heap, 300, KW_MS(10));               /* waits 10 ms for somebody to free memory
                                                             * 다른 쪽에서 메모리를 해제할 때까지 10 ms 기다린다. */
    doc_print("300 bytes: %s, 300 more: %s\n", a ? "yes" : "no", b ? "yes" : "no");
    kw_heap_free(&heap, a);
    doc_print("%u bytes free\n", heap.free_bytes);
}
/* doc:end heap */

void doc_main(void)
{
    pool();
    any_size();
}

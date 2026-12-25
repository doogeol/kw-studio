/* doc/kernel/memory.md: blocks of one size, blocks of any size. */
#include "doc_snip.h"

/* doc:begin pool */
#define BLOCKS 3
static kw_pool_t frames;
static void *frames_mem[BLOCKS][64 / sizeof(void *)];       /* 64 bytes each, aligned for a pointer */

static void pool(void)
{
    void *f[BLOCKS + 1];

    (void)kw_pool_init(&frames, frames_mem, sizeof frames_mem[0], BLOCKS);
    for (int i = 0; i < BLOCKS + 1; i++)
        f[i] = kw_pool_alloc(&frames);                      /* never waits, also in an interrupt handler */
    doc_print("the fourth of three: %s\n", f[BLOCKS] == NULL ? "NULL" : "a block");
    for (int i = 0; i < BLOCKS; i++)
        kw_pool_free(&frames, f[i]);
    doc_print("free again: %u\n", frames.nfree);
}
/* doc:end pool */

/* doc:begin heap */
static kw_heap_t heap;
static uint32_t heap_mem[128] __attribute__((aligned(8)));  /* 512 bytes: 16 for the area, 8 for every block */

static void any_size(void)
{
    void *a, *b;

    (void)kw_heap_init(&heap, heap_mem, sizeof heap_mem);
    a = kw_heap_alloc(&heap, 300, KW_NO_WAIT);
    b = kw_heap_alloc(&heap, 300, KW_MS(10));               /* waits 10 ms for somebody to free memory */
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

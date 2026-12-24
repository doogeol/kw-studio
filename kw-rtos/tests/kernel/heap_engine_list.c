/* The list engine for test_heap_engines.c, whatever KW_CFG_HEAP_TLSF of the program is. */
#include "heap_engines.h"
#include "kw_heap_list.h"

/* The list has every free block once, in the order of the addresses, and no two that touch. */
static int engine_lists(const kw_heap_t *h, uint32_t free_blocks)
{
    const struct free_blk *b;

    for (b = (const struct free_blk *)h->engine; b; b = b->next, free_blocks--) {
        if (b->h.tag != HEAP_FREE || (b->h.size & 7u) || b->h.size < MIN_BLOCK || ((uintptr_t)b & 7u))
            return __LINE__;
        if (b->next && (const uint8_t *)b + b->h.size >= (const uint8_t *)b->next)
            return __LINE__;
    }
    return free_blocks ? __LINE__ : 0;
}

#define ENGINE_NAME  "list"
#define ENGINE       heap_list
#define ENGINE_BLOCK ((uint32_t)sizeof(struct hdr))
#include "heap_engine.inc"

/* The list engine for test_heap_engines.c, whatever KW_CFG_HEAP_TLSF of the program is.
 * 프로그램의 KW_CFG_HEAP_TLSF와 관계없이 test_heap_engines.c에서 쓰는 리스트 구현이다. */
#include "heap_engines.h"
#include "kw_heap_list.h"

/* The list has every free block once, in the order of the addresses, and no two that touch.
 * 모든 빈 블록이 주소 순으로 한 번씩 목록에 있으며 서로 맞닿은 블록은 없다. */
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

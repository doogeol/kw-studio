/* The TLSF engine for test_heap_engines.c, whatever KW_CFG_HEAP_TLSF of the program is, with the assertions of the library.
 * Needs third_party/tlsf/libc in front of the headers of the C library.
 * 프로그램의 KW_CFG_HEAP_TLSF와 관계없이 test_heap_engines.c에서 쓰는 TLSF 구현이다. 라이브러리의 단언문을 켠다. C 라이브러리
 * 헤더보다 third_party/tlsf/libc가 앞에 와야 한다. */
#include "heap_engines.h"
#define tlsf_assert(condition) do { if (!(condition)) heap_assert_failed(__LINE__); } while (0)
#include "kw_heap_tlsf.h"

/* The checks of the library, and the number and the alignment of the blocks in its lists.
 * 라이브러리 자체 검사와 목록의 블록 수 및 정렬을 확인한다. */
static int engine_lists(const kw_heap_t *h, uint32_t free_blocks)
{
    control_t *c = (control_t *)h->engine;
    const struct kw_heap_region *r;
    const block_header_t *b;
    int fl, sl;

    if (!c)
        return free_blocks ? __LINE__ : 0;
    if (tlsf_check(c))
        return __LINE__;
    for (r = h->regions; r; r = r->next)
        if (tlsf_check_pool((pool_t)kw_eng_first(h, r)))
            return __LINE__;
    for (fl = 0; fl < FL_INDEX_COUNT; fl++)
        for (sl = 0; sl < SL_INDEX_COUNT; sl++)
            for (b = c->blocks[fl][sl]; b != &c->block_null; b = b->next_free, free_blocks--)
                if (((uintptr_t)block_to_ptr(b) & 7u) || ((block_size(b) + ENG_H) & 7u))
                    return __LINE__;
    return free_blocks ? __LINE__ : 0;
}

#define ENGINE_NAME  "tlsf"
#define ENGINE       heap_tlsf
#define ENGINE_BLOCK ENG_H
#include "heap_engine.inc"

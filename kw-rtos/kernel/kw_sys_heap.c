/* The system heap (KW_CFG_SYS_HEAP): kw_malloc() on all RAM that the image leaves free. The pieces come from
 * kw_heap_pieces[], which the build makes from the memory nodes of the devicetree (scripts/kwheap.py).
 * 시스템 힙(KW_CFG_SYS_HEAP)은 이미지가 쓰고 남긴 RAM 전체에서 kw_malloc()을 제공한다. 메모리 조각은 빌드할 때 devicetree의
 * 메모리 노드로 만든 kw_heap_pieces[]에서 가져온다(scripts/kwheap.py). */
#include <string.h>
#include "kw_internal.h"

kw_heap_t kw_sys_heap;

/* Boot context, before drivers and other cores. The largest piece goes first: it holds the table of TLSF. Pieces that are
 * too small for a region are left out.
 * 부팅 중 드라이버나 다른 코어가 시작하기 전에 호출한다. TLSF 테이블을 담을 가장 큰 조각을 먼저 넣는다. 영역을 만들기에 너무
 * 작은 조각은 제외한다. */
void kw_sys_heap_init(void)
{
    const struct kw_heap_piece *p, *end = kw_heap_pieces + kw_heap_npieces, *first = NULL;

    for (p = kw_heap_pieces; p != end; p++)
        if (!p->flags && (!first || p->end - p->start > first->end - first->start))
            first = p;
    (void)kw_heap_init(&kw_sys_heap, NULL, 0);
    if (!first)
        return;
    (void)kw_heap_add(&kw_sys_heap, first->start, (uint32_t)(first->end - first->start));
    for (p = kw_heap_pieces; p != end; p++)
        if (!p->flags && p != first)
            (void)kw_heap_add(&kw_sys_heap, p->start, (uint32_t)(p->end - p->start));
}

void *kw_malloc(uint32_t size)
{
    return kw_heap_alloc(&kw_sys_heap, size, KW_NO_WAIT);
}

void kw_free(void *ptr)
{
    kw_heap_free(&kw_sys_heap, ptr);
}

void *kw_calloc(uint32_t n, uint32_t size)
{
    uint64_t bytes = (uint64_t)n * size;
    void *p;

    if (bytes >> 32)
        return NULL;
    p = kw_malloc((uint32_t)bytes);
    if (p)
        memset(p, 0, (uint32_t)bytes);
    return p;
}

void *kw_realloc(void *ptr, uint32_t size)
{
    return kw_heap_realloc(&kw_sys_heap, ptr, size);
}

void *kw_malloc_aligned(uint32_t align, uint32_t size)
{
    return kw_heap_alloc_aligned(&kw_sys_heap, align, size);
}

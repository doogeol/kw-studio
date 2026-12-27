/* The TLSF engine of the heap (KW_CFG_HEAP_TLSF=1): third_party/tlsf, and what this kernel needs around it. Included by
 * kw_heap.c only, whose lock is held in every function here.
 *
 * tlsf.c becomes a part of the including file, because the code here calls its static functions. What that gives:
 *  - Blocks are aligned to 8 bytes, although the library aligns to 4 on a 32-bit CPU: every block has 8k + 4 bytes and a
 *    header of 4, and the first block of a region starts at a multiple of 8. Splitting and joining keep that.
 *  - A region is at most 1 << KW_CFG_HEAP_TLSF_MAX_LOG2 bytes. tlsf_add_pool() would also take a free block of exactly
 *    that size, for which there is no list, and write behind the table.
 *  - A failed search looks at a few blocks of the request's own class. The library starts one class above it, so that every
 *    block it finds fits, and would refuse the largest block of a heap that is wholly free.
 *  - A pointer that is no block in use is refused.
 *
 * h->engine is the table of the library. It lies behind the descriptor of the first region.
 * TLSF 방식의 힙 구현이다(KW_CFG_HEAP_TLSF=1). third_party/tlsf에 커널에 필요한 처리를 덧붙였다. kw_heap.c만 이 파일을
 * 포함하며 여기의 모든 함수는 해당 잠금을 잡고 실행한다. 여기서 tlsf.c의 static 함수를 호출하므로 tlsf.c를 포함하는 파일의
 * 일부로 빌드한다. 이로써 다음을 보장한다. 라이브러리는 32비트 CPU에서 4바이트 정렬을 쓰지만 여기서는 블록을 8바이트 경계에
 * 맞춘다. 각 블록은 8k + 4바이트에 헤더 4바이트가 붙고 영역의 첫 블록은 8의 배수 주소에서 시작한다. 분할과 병합 후에도 이
 * 조건을 유지한다. 영역은 최대 1 << KW_CFG_HEAP_TLSF_MAX_LOG2 바이트다. tlsf_add_pool()은 이 크기와 정확히 같은 빈 블록도
 * 받지만 해당 목록이 없어 테이블 뒤에 쓰게 된다. 검색이 실패하면 요청한 크기의 클래스에서 블록 몇 개를 더 확인한다.
 * 라이브러리는 찾은 블록이 무조건 맞도록 한 단계 큰 클래스에서 시작하므로 힙 전체가 비어 있어도 가장 큰 블록을 거부할 수 있다.
 * 사용 중인 블록을 가리키지 않는 포인터는 거부한다. h->engine은 라이브러리의 테이블이며 첫 영역 설명자 뒤에 놓인다. */
#ifndef KW_HEAP_TLSF_H
#define KW_HEAP_TLSF_H

#define TLSF_FL_INDEX_MAX         KW_CFG_HEAP_TLSF_MAX_LOG2
#define TLSF_SL_INDEX_COUNT_LOG2  KW_CFG_HEAP_TLSF_SL_LOG2
/* The library checks itself with assertions, and prints in functions that nobody calls here. A test may bring its own
 * tlsf_assert(). The three headers of the C library that it includes for them are empty files (third_party/tlsf/libc). They
 * are included here first, so that the macro printf meets no declaration where another file of that name is found.
 * 라이브러리는 단언문으로 자체 검사하며 여기서 호출하지 않는 함수들에서 출력을 한다. 테스트는 자체 tlsf_assert()를 제공해도
 * 된다. 이 용도로 포함하는 C 라이브러리 헤더 세 개는 빈 파일이다(third_party/tlsf/libc). 같은 이름의 다른 파일이 발견되더라도
 * printf 매크로가 선언과 충돌하지 않도록 먼저 여기서 포함한다. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#ifndef tlsf_assert
#define tlsf_assert(condition) ((void)0)
#endif
#define printf(...) ((void)0)
#ifndef _DEBUG                          /* a macro of some compilers, which the library tests without asking for it
                                         * 일부 컴파일러가 정의하는 매크로로, 라이브러리는 정의 여부를 확인하지 않고 검사한다 */
#define _DEBUG 0
#endif
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "../third_party/tlsf/tlsf.c"
#pragma GCC diagnostic pop
#undef printf

#define ENG_H           ((uint32_t)sizeof(size_t))              /* bytes of administration per block / 블록당 관리용 바이트 수 */
/* Bytes of the first region behind its descriptor that belong to the engine.
 * 첫 영역에서 설명자 뒤에 구현용으로 쓰는 바이트 수다. */
#define ENG_TABLE       ((uint32_t)((sizeof(control_t) + 7u) & ~(size_t)7u))
#define ENG_REGION_MAX  (1u << KW_CFG_HEAP_TLSF_MAX_LOG2)       /* most bytes of a region, without the table
                                                                 * 테이블을 뺀 영역의 최대 바이트 수 */
/* KW_HEAP_OVERHEAD: descriptor, table, and the header of the mark at the end.
 * KW_HEAP_OVERHEAD에는 설명자, 테이블, 끝 표식의 헤더가 포함된다. */
#define ENG_OVERHEAD    ((uint32_t)sizeof(struct kw_heap_region) + ENG_TABLE + ENG_H)
#define ENG_LOOK        4u      /* blocks of the request's own class that a failed search looks at
                                 * 검색 실패 시 요청과 같은 클래스에서 확인할 블록 수 */

_Static_assert((sizeof(struct kw_heap_region) + sizeof(size_t)) % 8u == 0u, "the first block starts at a multiple of 8");

/* Where the header of the first block of a region lies.
 * 영역의 첫 블록 헤더 위치다. */
static uintptr_t kw_eng_first(const kw_heap_t *h, const struct kw_heap_region *r)
{
    return (uintptr_t)(r + 1) + (r == h->regions ? ENG_TABLE : 0u);
}

/* Bytes of the block for a request, so that block and header are a multiple of 8. 0: larger than any block. A size of
 * ENG_REGION_MAX or more has no list: the library must not see one.
 * 블록과 헤더의 합이 8의 배수가 되도록 요청에 필요한 블록의 바이트 수를 구한다. 0이면 어떤 블록보다도 크다. ENG_REGION_MAX
 * 이상은 해당 목록이 없어 라이브러리에 넘기면 안 된다. */
static size_t kw_eng_need(uint32_t size)
{
    size_t need;

    if (size > ENG_REGION_MAX - 8u)
        return 0;
    need = (((size_t)size + ENG_H + 7u) & ~(size_t)7u) - ENG_H;
    return need < block_size_min ? block_size_min : need;
}

/* A new region: r->size is set, and r is the first one if the heap has none.
 * 새 영역이다. r->size는 이미 설정됐다. 힙에 다른 영역이 없으면 r이 첫 영역이다. */
static void kw_eng_add(kw_heap_t *h, struct kw_heap_region *r)
{
    uint32_t used = ENG_OVERHEAD - ENG_TABLE;
    uint8_t *start = (uint8_t *)(r + 1);

    if (!h->engine) {
        h->engine = start;
        control_construct((control_t *)h->engine);
        start += ENG_TABLE;
        used += ENG_TABLE;
    }
    (void)tlsf_add_pool(h->engine, start, r->size - used + ENG_H);
    h->free_bytes += r->size - used;
}

static void *kw_eng_alloc(kw_heap_t *h, uint32_t size)
{
    control_t *c = (control_t *)h->engine;
    size_t need = kw_eng_need(size);
    block_header_t *b;
    uint32_t look = ENG_LOOK;
    int fl, sl;

    if (!c || !need)
        return NULL;
    b = block_locate_free(c, need);
    if (!b) {
        mapping_insert(need, &fl, &sl);
        for (b = c->blocks[fl][sl]; ; b = b->next_free, look--) {
            if (b == &c->block_null || !look)
                return NULL;
            if (block_size(b) >= need)
                break;
        }
        remove_free_block(c, b, fl, sl);
    }
    b = block_from_ptr(block_prepare_used(c, b, need));
    h->free_bytes -= (uint32_t)block_size(b) + ENG_H;
    return block_to_ptr(b);
}

/* align: a power of two above 8. The library asks for a block with room to spare: a request can fail that would just fit.
 * align은 8보다 큰 2의 거듭제곱이다. 라이브러리가 여유 공간이 있는 블록을 요청하므로 딱 맞는 요청도 실패할 수 있다. */
static void *kw_eng_aligned(kw_heap_t *h, uint32_t align, uint32_t size)
{
    size_t need = kw_eng_need(size);
    void *p;

    if (!h->engine || !need || align >= ENG_REGION_MAX)
        return NULL;
    p = tlsf_memalign(h->engine, align, need);
    if (p)
        h->free_bytes -= (uint32_t)block_size(block_from_ptr(p)) + ENG_H;
    return p;
}

/* The block at ptr if it is a block in use of this heap, else NULL. A pointer into the middle of a block is accepted if the
 * data there looks like two headers that fit each other.
 * ptr이 이 힙에서 사용 중인 블록이면 그 블록을, 아니면 NULL을 반환한다. 블록 중간의 데이터가 서로 맞물리는 두 헤더처럼 보이면
 * 그곳을 가리키는 포인터도 허용한다. */
static block_header_t *kw_eng_block(const kw_heap_t *h, const void *ptr)
{
    const struct kw_heap_region *r;
    uintptr_t p = (uintptr_t)ptr, end;
    size_t header, size;

    for (r = h->regions; ; r = r->next) {
        if (!r)
            return NULL;
        if (p - (uintptr_t)r < r->size)
            break;
    }
    if ((p & 7u) || p < kw_eng_first(h, r) + ENG_H)
        return NULL;
    end = (uintptr_t)r + r->size - ENG_H;                       /* header of the end mark / 끝 표식의 헤더 */
    header = ((const size_t *)ptr)[-1];
    size = header & ~(size_t)3u;
    if ((header & 1u) || ((size + ENG_H) & 7u) || size < block_size_min || size > end - p)
        return NULL;                                            /* free, or no header / 비어 있거나 헤더가 없음 */
    if (*(const size_t *)(p + size) & 2u)
        return NULL;                                            /* the block behind it says: free
                                                                 * 뒤 블록에 비어 있다고 표시됨 */
    return block_from_ptr(ptr);
}

/* 0, or -1 if ptr is not a block in use: nothing has changed then.
 * 성공하면 0이다. ptr이 사용 중인 블록이 아니면 아무것도 바꾸지 않고 -1을 반환한다. */
static int kw_eng_free(kw_heap_t *h, void *ptr)
{
    block_header_t *b = kw_eng_block(h, ptr);

    if (!b)
        return -1;
    h->free_bytes += (uint32_t)block_size(b) + ENG_H;
    tlsf_free(h->engine, ptr);
    return 0;
}

/* Change a block to `size` bytes where it is: 0. 1: not possible, *old is what it holds, less than `size`. -1: not a block
 * in use.
 * 블록을 제자리에서 `size` 바이트로 바꾸면 0을 반환한다. 불가능하면 1을 반환하며 *old에는 `size`보다 작은 현재 용량이 담긴다.
 * 사용 중인 블록이 아니면 -1을 반환한다. */
static int kw_eng_resize(kw_heap_t *h, void *ptr, uint32_t size, uint32_t *old)
{
    control_t *c = (control_t *)h->engine;
    block_header_t *b = kw_eng_block(h, ptr), *next;
    size_t need = kw_eng_need(size);

    if (!b)
        return -1;
    *old = (uint32_t)block_size(b);
    if (!need)
        return 1;
    if (need > *old) {
        next = block_next(b);
        if (!block_is_free(next) || need > *old + block_size(next) + ENG_H)
            return 1;
        (void)block_merge_next(c, b);
        block_mark_as_used(b);
    }
    block_trim_used(c, b, need);
    h->free_bytes += *old;
    h->free_bytes -= (uint32_t)block_size(b);
    return 0;
}

/* Add the blocks of a region to *out.
 * 한 영역의 블록을 *out에 더한다. */
static void kw_eng_walk(const kw_heap_t *h, const struct kw_heap_region *r, struct kw_heap_info *out)
{
    const block_header_t *b = block_from_ptr((const uint8_t *)kw_eng_first(h, r) + ENG_H);
    uint32_t size;

    for (; (size = (uint32_t)block_size(b)) != 0u; b = block_next(b)) {
        if (!block_is_free(b)) {
            out->used_blocks++;
            continue;
        }
        out->free_blocks++;
        out->free_bytes += size + ENG_H;
        if (out->largest < size)
            out->largest = size;
    }
}

/* The largest request that succeeds: the largest of the blocks that kw_eng_alloc() looks at in the highest class, or else
 * the least size of that class.
 * 성공 가능한 최대 요청 크기다. 최상위 클래스에서 kw_eng_alloc()이 확인하는 블록 중 가장 큰 크기 또는 그 클래스의 최소 크기다. */
static uint32_t kw_eng_largest(const kw_heap_t *h, uint32_t largest)
{
    const control_t *c = (const control_t *)h->engine;
    const block_header_t *b;
    uint32_t size = 0, look = ENG_LOOK;
    int fl, sl;

    if (!largest)
        return 0;
    mapping_insert(largest, &fl, &sl);
    for (b = c->blocks[fl][sl]; b != &c->block_null && look; b = b->next_free, look--)
        if (size < block_size(b))
            size = (uint32_t)block_size(b);
    return size;
}

#endif /* KW_HEAP_TLSF_H / KW_HEAP_TLSF_H 끝 */

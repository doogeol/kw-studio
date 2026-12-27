/* The list engine of the heap (KW_CFG_HEAP_TLSF=0): first fit in a list of the free blocks in the order of their
 * addresses, joined at once. Included by kw_heap.c only, whose lock is held in every function here.
 *
 * h->engine is the first free block. The descriptor of a region lies in front of its first block and is never a block, so
 * blocks of two regions are never neighbours, not even where the regions touch.
 * 목록 방식의 힙 구현이다(KW_CFG_HEAP_TLSF=0). 주소순으로 정렬한 빈 블록 목록에서 처음으로 크기가 맞는 블록을 찾고 이웃한 빈
 * 블록은 즉시 합친다. kw_heap.c만 이 파일을 포함하며 여기의 모든 함수는 해당 잠금을 잡고 실행한다. h->engine은 첫 빈 블록이다.
 * 영역 설명자는 첫 블록 앞에 있고 그 자체는 블록이 아니다. 따라서 영역이 맞닿아도 서로 다른 영역의 블록이 이웃할 수 없다. */
#ifndef KW_HEAP_LIST_H
#define KW_HEAP_LIST_H

#define HEAP_ALIGN   8u
#define HEAP_USED    0xA110C8EDu
#define HEAP_FREE    0xF4EEB10Cu

#define ENG_TABLE       0u              /* bytes of the first region behind its descriptor that belong to the engine
                                         * 첫 영역에서 설명자 뒤에 구현용으로 쓰는 바이트 수 */
#define ENG_OVERHEAD    16u             /* KW_HEAP_OVERHEAD: the descriptor, rounded up to 8
                                         * KW_HEAP_OVERHEAD는 설명자 크기를 8의 배수로 올림한 값 */
#define ENG_REGION_MAX  0u              /* most bytes of a region; 0: any number / 영역의 최대 바이트 수로 0은 제한 없음 */

struct hdr {
    uint32_t size;              /* whole block, header included / 헤더를 포함한 전체 블록 */
    uint32_t tag;               /* HEAP_USED / HEAP_FREE: catches bad frees / HEAP_USED / HEAP_FREE로 잘못된 해제를 감지한다 */
};

struct free_blk {
    struct hdr h;
    struct free_blk *next;      /* next free block at a higher address / 주소가 더 높은 다음 빈 블록 */
};

#define MIN_BLOCK ((uint32_t)((sizeof(struct free_blk) + HEAP_ALIGN - 1) & ~(HEAP_ALIGN - 1)))
#define FIRST_BLOCK(r) ((struct hdr *)(void *)((uint8_t *)(r) + ENG_OVERHEAD))
_Static_assert(sizeof(struct kw_heap_region) <= ENG_OVERHEAD, "the first block follows the descriptor");

static uint32_t kw_eng_need(uint32_t size)
{
    uint32_t need = (size + (uint32_t)sizeof(struct hdr) + HEAP_ALIGN - 1) & ~(HEAP_ALIGN - 1);

    return need < MIN_BLOCK ? MIN_BLOCK : need;
}

/* 0, or -1 if ptr is not a block in use: nothing has changed then.
 * 성공하면 0이다. ptr이 사용 중인 블록이 아니면 아무것도 바꾸지 않고 -1을 반환한다. */
static int kw_eng_free(kw_heap_t *h, void *ptr)
{
    struct free_blk *b = (struct free_blk *)(void *)((uint8_t *)ptr - sizeof(struct hdr)), *prev = NULL, *next;

    if (b->h.tag != HEAP_USED)          /* double free or corruption / 중복 해제 또는 손상 */
        return -1;
    for (next = (struct free_blk *)h->engine; next && next < b; prev = next, next = next->next) { }
    h->free_bytes += b->h.size;
    b->h.tag = HEAP_FREE;
    b->next = next;
    if (next && (uint8_t *)b + b->h.size == (uint8_t *)next) {   /* merge up / 위쪽과 합친다 */
        b->h.size += next->h.size;
        b->next = next->next;
    }
    if (prev && (uint8_t *)prev + prev->h.size == (uint8_t *)b) { /* merge down / 아래쪽과 합친다 */
        prev->h.size += b->h.size;
        prev->next = b->next;
    } else if (prev) {
        prev->next = b;
    } else {
        h->engine = b;
    }
    return 0;
}

/* A new region: r->size is set.
 * 새 영역이다. r->size는 이미 설정됐다. */
static void kw_eng_add(kw_heap_t *h, struct kw_heap_region *r)
{
    struct hdr *b = FIRST_BLOCK(r);

    b->size = r->size - ENG_OVERHEAD;
    b->tag = HEAP_USED;
    (void)kw_eng_free(h, b + 1);
}

/* Take `need` bytes from the start of the free block b, to which *pp leads; what is left stays free.
 * *pp가 가리키는 빈 블록 b의 시작부터 `need` 바이트를 가져간다. 나머지는 빈 상태로 둔다. */
static void *kw_eng_take(kw_heap_t *h, struct free_blk **pp, struct free_blk *b, uint32_t need)
{
    if (b->h.size - need >= MIN_BLOCK) {        /* split: keep the tail free / 분할한 뒤 뒷부분은 빈 상태로 둔다 */
        struct free_blk *rest = (struct free_blk *)(void *)((uint8_t *)b + need);
        rest->h.size = b->h.size - need;
        rest->h.tag = HEAP_FREE;
        rest->next = b->next;
        *pp = rest;
        b->h.size = need;
    } else {
        *pp = b->next;
    }
    b->h.tag = HEAP_USED;
    h->free_bytes -= b->h.size;
    return (uint8_t *)b + sizeof(struct hdr);
}

static void *kw_eng_alloc(kw_heap_t *h, uint32_t size)
{
    struct free_blk **pp = (struct free_blk **)&h->engine, *b;
    uint32_t need;

    if (size > 0x7FFFFFF0u)
        return NULL;
    need = kw_eng_need(size);
    for (b = *pp; b; pp = &b->next, b = b->next)
        if (b->h.size >= need)
            return kw_eng_take(h, pp, b, need);
    return NULL;
}

/* align: a power of two above HEAP_ALIGN. What lies in front of the block stays a free block.
 * align은 HEAP_ALIGN보다 큰 2의 거듭제곱이다. 블록 앞의 공간은 빈 블록으로 둔다. */
static void *kw_eng_aligned(kw_heap_t *h, uint32_t align, uint32_t size)
{
    struct free_blk **pp = (struct free_blk **)&h->engine, *b, *use;
    uint32_t need, gap;

    if (size > 0x7FFFFFF0u || align > 0x40000000u)
        return NULL;
    need = kw_eng_need(size);
    for (b = *pp; b; pp = &b->next, b = b->next) {
        gap = (uint32_t)(0u - ((uintptr_t)b + sizeof(struct hdr))) & (align - 1u);
        while (gap && gap < MIN_BLOCK)          /* no room for a free block / 빈 블록 하나를 둘 공간이 없다 */
            gap += align;
        if (b->h.size < gap || b->h.size - gap < need)
            continue;
        if (!gap)
            return kw_eng_take(h, pp, b, need);
        use = (struct free_blk *)(void *)((uint8_t *)b + gap);
        use->h.size = b->h.size - gap;
        use->next = b->next;
        b->h.size = gap;
        return kw_eng_take(h, &b->next, use, need);
    }
    return NULL;
}

/* Change a block to `size` bytes where it is: 0. 1: not possible, *old is what it holds, less than `size`. -1: not a block
 * in use.
 * 블록을 제자리에서 `size` 바이트로 바꾸면 0을 반환한다. 불가능하면 1을 반환하며 *old에는 `size`보다 작은 현재 용량이 담긴다.
 * 사용 중인 블록이 아니면 -1을 반환한다. */
static int kw_eng_resize(kw_heap_t *h, void *ptr, uint32_t size, uint32_t *old)
{
    struct hdr *b = (struct hdr *)ptr - 1, *tail;
    struct free_blk **pp, *next;
    uint32_t need, more;

    if (b->tag != HEAP_USED)
        return -1;
    *old = b->size - (uint32_t)sizeof(struct hdr);
    if (size > 0x7FFFFFF0u)
        return 1;
    need = kw_eng_need(size);
    if (need > b->size) {
        for (pp = (struct free_blk **)&h->engine; (next = *pp) != NULL && (uint8_t *)next < (uint8_t *)b + b->size;
             pp = &next->next) { }
        more = need - b->size;
        if ((uint8_t *)next != (uint8_t *)b + b->size || next->h.size < more)
            return 1;
        if (more < MIN_BLOCK)                   /* the piece that is taken is a block for a moment; next is one, too
                                                 * 가져간 조각도 잠시 블록이 되며 next도 블록이다 */
            more = MIN_BLOCK;
        (void)kw_eng_take(h, pp, next, more);
        b->size += next->h.size;
        next->h.tag = HEAP_FREE;                /* no header any more / 이제 헤더가 아니다 */
    }
    if (b->size - need >= MIN_BLOCK) {
        tail = (struct hdr *)(void *)((uint8_t *)b + need);
        tail->size = b->size - need;
        tail->tag = HEAP_USED;
        b->size = need;
        (void)kw_eng_free(h, tail + 1);
    }
    return 0;
}

/* Add the blocks of a region to *out.
 * 한 영역의 블록을 *out에 더한다. */
static void kw_eng_walk(const kw_heap_t *h, const struct kw_heap_region *r, struct kw_heap_info *out)
{
    const uint8_t *p = (const uint8_t *)FIRST_BLOCK(r), *end = (const uint8_t *)r + r->size;
    const struct hdr *b;

    (void)h;
    for (; p < end; p += b->size) {
        b = (const struct hdr *)(const void *)p;
        if (b->tag == HEAP_USED) {
            out->used_blocks++;
            continue;
        }
        out->free_blocks++;
        out->free_bytes += b->size;
        if (out->largest < b->size - (uint32_t)sizeof(*b))
            out->largest = b->size - (uint32_t)sizeof(*b);
    }
}

/* The largest request that succeeds, where `largest` is the largest free block: every block that fits is found.
 * 성공 가능한 최대 요청 크기를 구한다. `largest`는 가장 큰 빈 블록이다. 맞는 블록이 있으면 반드시 찾는다. */
static uint32_t kw_eng_largest(const kw_heap_t *h, uint32_t largest)
{
    (void)h;
    return largest;
}

#endif /* KW_HEAP_LIST_H / KW_HEAP_LIST_H 끝 */

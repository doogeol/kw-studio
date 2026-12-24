/* The list engine of the heap (KW_CFG_HEAP_TLSF=0): first fit in a list of the free blocks in the order of their
 * addresses, joined at once. Included by kw_heap.c only, whose lock is held in every function here.
 *
 * h->engine is the first free block. The descriptor of a region lies in front of its first block and is never a block, so
 * blocks of two regions are never neighbours, not even where the regions touch. */
#ifndef KW_HEAP_LIST_H
#define KW_HEAP_LIST_H

#define HEAP_ALIGN   8u
#define HEAP_USED    0xA110C8EDu
#define HEAP_FREE    0xF4EEB10Cu

#define ENG_TABLE       0u              /* bytes of the first region behind its descriptor that belong to the engine */
#define ENG_OVERHEAD    16u             /* KW_HEAP_OVERHEAD: the descriptor, rounded up to 8 */
#define ENG_REGION_MAX  0u              /* most bytes of a region; 0: any number */

struct hdr {
    uint32_t size;              /* whole block, header included */
    uint32_t tag;               /* HEAP_USED / HEAP_FREE: catches bad frees */
};

struct free_blk {
    struct hdr h;
    struct free_blk *next;      /* next free block at a higher address */
};

#define MIN_BLOCK ((uint32_t)((sizeof(struct free_blk) + HEAP_ALIGN - 1) & ~(HEAP_ALIGN - 1)))
#define FIRST_BLOCK(r) ((struct hdr *)(void *)((uint8_t *)(r) + ENG_OVERHEAD))
_Static_assert(sizeof(struct kw_heap_region) <= ENG_OVERHEAD, "the first block follows the descriptor");

static uint32_t kw_eng_need(uint32_t size)
{
    uint32_t need = (size + (uint32_t)sizeof(struct hdr) + HEAP_ALIGN - 1) & ~(HEAP_ALIGN - 1);

    return need < MIN_BLOCK ? MIN_BLOCK : need;
}

/* 0, or -1 if ptr is not a block in use: nothing has changed then. */
static int kw_eng_free(kw_heap_t *h, void *ptr)
{
    struct free_blk *b = (struct free_blk *)(void *)((uint8_t *)ptr - sizeof(struct hdr)), *prev = NULL, *next;

    if (b->h.tag != HEAP_USED)          /* double free or corruption */
        return -1;
    for (next = (struct free_blk *)h->engine; next && next < b; prev = next, next = next->next) { }
    h->free_bytes += b->h.size;
    b->h.tag = HEAP_FREE;
    b->next = next;
    if (next && (uint8_t *)b + b->h.size == (uint8_t *)next) {   /* merge up */
        b->h.size += next->h.size;
        b->next = next->next;
    }
    if (prev && (uint8_t *)prev + prev->h.size == (uint8_t *)b) { /* merge down */
        prev->h.size += b->h.size;
        prev->next = b->next;
    } else if (prev) {
        prev->next = b;
    } else {
        h->engine = b;
    }
    return 0;
}

/* A new region: r->size is set. */
static void kw_eng_add(kw_heap_t *h, struct kw_heap_region *r)
{
    struct hdr *b = FIRST_BLOCK(r);

    b->size = r->size - ENG_OVERHEAD;
    b->tag = HEAP_USED;
    (void)kw_eng_free(h, b + 1);
}

/* Take `need` bytes from the start of the free block b, to which *pp leads; what is left stays free. */
static void *kw_eng_take(kw_heap_t *h, struct free_blk **pp, struct free_blk *b, uint32_t need)
{
    if (b->h.size - need >= MIN_BLOCK) {        /* split: keep the tail free */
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

/* align: a power of two above HEAP_ALIGN. What lies in front of the block stays a free block. */
static void *kw_eng_aligned(kw_heap_t *h, uint32_t align, uint32_t size)
{
    struct free_blk **pp = (struct free_blk **)&h->engine, *b, *use;
    uint32_t need, gap;

    if (size > 0x7FFFFFF0u || align > 0x40000000u)
        return NULL;
    need = kw_eng_need(size);
    for (b = *pp; b; pp = &b->next, b = b->next) {
        gap = (uint32_t)(0u - ((uintptr_t)b + sizeof(struct hdr))) & (align - 1u);
        while (gap && gap < MIN_BLOCK)          /* no room for a free block */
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
 * in use. */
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
        if (more < MIN_BLOCK)                   /* the piece that is taken is a block for a moment; next is one, too */
            more = MIN_BLOCK;
        (void)kw_eng_take(h, pp, next, more);
        b->size += next->h.size;
        next->h.tag = HEAP_FREE;                /* no header any more */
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

/* Add the blocks of a region to *out. */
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

/* The largest request that succeeds, where `largest` is the largest free block: every block that fits is found. */
static uint32_t kw_eng_largest(const kw_heap_t *h, uint32_t largest)
{
    (void)h;
    return largest;
}

#endif /* KW_HEAP_LIST_H */

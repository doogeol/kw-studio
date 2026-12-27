/* What both engines share here; ENGINE_NAME, ENGINE and engine_lists() come from the file that includes this.
 * 두 구현이 공유하는 부분이다. ENGINE_NAME, ENGINE, engine_lists()는 이 파일을 포함하는 쪽에서 제공한다. */
static void add(kw_heap_t *h, void *mem, uint32_t size)
{
    uintptr_t lo = ((uintptr_t)mem + 7u) & ~(uintptr_t)7u, hi = ((uintptr_t)mem + size) & ~(uintptr_t)7u;
    struct kw_heap_region *r = (struct kw_heap_region *)lo, **pp;

    r->next = NULL;
    r->size = (uint32_t)(hi - lo);
    for (pp = &h->regions; *pp; pp = &(*pp)->next) { }
    *pp = r;
    kw_eng_add(h, r);
}

static uint32_t largest(kw_heap_t *h, uint32_t *request)
{
    const struct kw_heap_region *r;
    struct kw_heap_info info = { 0 };

    for (r = h->regions; r; r = r->next)
        kw_eng_walk(h, r, &info);
    *request = kw_eng_largest(h, info.largest);
    return info.largest;
}

static int check(kw_heap_t *h, uint32_t *used)
{
    const struct kw_heap_region *r;
    struct kw_heap_info info = { 0 };

    for (r = h->regions; r; r = r->next)
        kw_eng_walk(h, r, &info);
    if (info.free_bytes != h->free_bytes)
        return __LINE__;
    *used = info.used_blocks;
    return engine_lists(h, info.free_blocks);
}

const struct heap_engine ENGINE = {
    ENGINE_NAME, ENGINE_BLOCK, ENG_OVERHEAD, add, kw_eng_alloc, kw_eng_aligned, kw_eng_free, kw_eng_resize, largest, check
};

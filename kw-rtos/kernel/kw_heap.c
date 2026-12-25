/* kw-rtos heap: blocks of any size out of one or more separate regions of RAM. Waiting, waking, locks and the chain of
 * regions are here; one of two engines finds the blocks (kw_heap_list.h, kw_heap_tlsf.h). An engine has these functions,
 * all called with the lock of the heap held:
 *   kw_eng_add()      make the memory of a new region a free block
 *   kw_eng_alloc()    a block, aligned to 8
 *   kw_eng_aligned()  a block with a larger alignment
 *   kw_eng_free()     take a block back, or refuse the pointer
 *   kw_eng_resize()   change a block where it is
 *   kw_eng_walk()     count the blocks of a region
 *   kw_eng_largest()  the largest request that would succeed */
#include <string.h>
#include "kw_internal.h"

#if KW_CFG_HEAP_TLSF && !defined(KW_EXPORT_SCAN)        /* the export step reads only the lines at the end of this file */
#include "kw_heap_tlsf.h"
#elif !KW_CFG_HEAP_TLSF
#include "kw_heap_list.h"
#endif
_Static_assert(KW_HEAP_OVERHEAD == ENG_OVERHEAD, "KW_HEAP_OVERHEAD in kw/kw.h");

uint32_t kw_heap_overhead(void)
{
    return KW_HEAP_OVERHEAD;
}

/* Any waiting thread may be served now: let them all try again. */
static void wake(kw_heap_t *h)
{
    kw_key_t key;

    if (!kw_nwait(&h->nwait))
        return;
    key = kw_lock();
    while (!kw_list_empty(&h->waitq))
        kw_unblock(kw_waitq_first(&h->waitq), KW_OK);
    kw_unlock(key);
}

int kw_heap_init(kw_heap_t *h, void *mem, uint32_t size)
{
    if (!h)
        return KW_EINVAL;
    kw_list_init(&h->waitq);
    h->engine = NULL;
    h->free_bytes = 0;
    h->nwait = 0;
    h->lock.locked = 0;
    h->regions = NULL;
    return mem || size ? kw_heap_add(h, mem, size) : KW_OK;
}

int kw_heap_add(kw_heap_t *h, void *mem, uint32_t size)
{
    uintptr_t lo = ((uintptr_t)mem + 7u) & ~(uintptr_t)7u, hi = ((uintptr_t)mem + size) & ~(uintptr_t)7u;
    struct kw_heap_region *r, **pp;
    uint32_t key, table, len;

    if (!h || !mem || hi <= lo || lo < (uintptr_t)mem)      /* the last: rounded up past the end of the address space */
        return KW_EINVAL;
    key = kw_spin_lock(&h->lock);
    table = h->regions ? 0u : ENG_TABLE;
    for (pp = &h->regions; (r = *pp) != NULL; pp = &r->next)
        if (lo < (uintptr_t)r + r->size && (uintptr_t)r < hi)
            break;
    if (r || hi - lo < KW_HEAP_REGION_MIN + table) {
        kw_spin_unlock(&h->lock, key);
        return KW_EINVAL;
    }
    for (; lo != hi; lo += len) {
        len = (uint32_t)(hi - lo);
        if (ENG_REGION_MAX != 0u && len - table > ENG_REGION_MAX) {
            len = ENG_REGION_MAX + table;
            if (hi - lo - len < KW_HEAP_REGION_MIN)     /* the rest must be a region, too */
                len -= KW_HEAP_REGION_MIN;
        }
        r = (struct kw_heap_region *)lo;
        r->next = NULL;
        r->size = len;
        *pp = r;
        pp = &r->next;
#if KW_CFG_MEM_STATS
        r->least_free = 0;
        h->regions->least_free -= h->free_bytes;
#endif
        kw_eng_add(h, r);
#if KW_CFG_MEM_STATS
        h->regions->least_free += h->free_bytes;        /* as if the region had been there all the time */
#endif
        table = 0;
    }
    kw_spin_unlock(&h->lock, key);
    wake(h);
    return KW_OK;
}

/* Lock held, after every change that can take memory. */
static inline void mark(kw_heap_t *h)
{
#if KW_CFG_MEM_STATS
    if (h->regions && h->free_bytes < h->regions->least_free)
        h->regions->least_free = h->free_bytes;
#else
    (void)h;
#endif
}

static void *alloc_guarded(kw_heap_t *h, uint32_t size)
{
    uint32_t key = kw_spin_lock(&h->lock);
    void *p = kw_eng_alloc(h, size);

    mark(h);
    kw_spin_unlock(&h->lock, key);
    return p;
}

/* The block lists are searched under the heap's own lock, so a long search
 * does not hold up the scheduler on other cores. The kernel lock is taken
 * only to wait for memory. A waiter counts itself in nwait before its last
 * attempt and a free looks at nwait after releasing, so neither misses the
 * other. */
void *kw_heap_alloc(kw_heap_t *h, uint32_t size, uint32_t timeout)
{
    int timed = timeout != KW_FOREVER;
    kw_tick_t deadline;
    kw_thread_t *cur;
    kw_key_t key;
    void *p;

    if (!size || size > 0x7FFFFFF0u)
        return NULL;
    p = alloc_guarded(h, size);
    if (p || timeout == KW_NO_WAIT || kw_arch_in_isr())
        return p;

    key = kw_lock();
    cur = kw_current();
    deadline = kw_now_locked() + timeout;
    for (;;) {
        kw_nwait_inc(&h->nwait);
        p = alloc_guarded(h, size);
        if (p || kw_noblock(key) || (timed && deadline <= kw_now_locked())) {
            kw_nwait_dec(&h->nwait);
            break;
        }
        cur->wait_counter = &h->nwait;
        kw_wait_prepare_abs(&h->waitq, timed, deadline);
        (void)kw_wait_commit(key);
        key = kw_lock();
        if (cur->wait_counter) {
            kw_nwait_dec(&h->nwait);
            cur->wait_counter = NULL;
        }
    }
    kw_unlock(key);
    return p;
}

void kw_heap_free(kw_heap_t *h, void *ptr)
{
    uint32_t key;
    int r;

    if (!ptr)
        return;
    key = kw_spin_lock(&h->lock);
    r = kw_eng_free(h, ptr);
    kw_spin_unlock(&h->lock, key);
    if (r)                              /* double free or corruption */
        kw_fatal_hook(3, NULL);
    else
        wake(h);
}

void *kw_heap_alloc_aligned(kw_heap_t *h, uint32_t align, uint32_t size)
{
    uint32_t key;
    void *p;

    if (!size || !align || (align & (align - 1u)))
        return NULL;
    key = kw_spin_lock(&h->lock);
    p = align > 8u ? kw_eng_aligned(h, align, size) : kw_eng_alloc(h, size);
    mark(h);
    kw_spin_unlock(&h->lock, key);
    return p;
}

int kw_heap_resize(kw_heap_t *h, void *ptr, uint32_t size, uint32_t *old)
{
    uint32_t key = kw_spin_lock(&h->lock);
    int r = kw_eng_resize(h, ptr, size, old);

    mark(h);
    kw_spin_unlock(&h->lock, key);
    if (r > 0)
        return KW_ENOMEM;
    if (r < 0) {
        kw_fatal_hook(3, NULL);
        return KW_EINVAL;
    }
    wake(h);                            /* it may have become smaller */
    return KW_OK;
}

void *kw_heap_realloc(kw_heap_t *h, void *ptr, uint32_t size)
{
    uint32_t old = 0;
    void *p;
    int r;

    if (!ptr)
        return kw_heap_alloc(h, size, KW_NO_WAIT);
    if (!size) {
        kw_heap_free(h, ptr);
        return NULL;
    }
    r = kw_heap_resize(h, ptr, size, &old);
    if (r != KW_ENOMEM)
        return r == KW_OK ? ptr : NULL;
    p = kw_heap_alloc(h, size, KW_NO_WAIT);
    if (p) {
        memcpy(p, ptr, old);
        kw_heap_free(h, ptr);
    }
    return p;
}

int kw_heap_info(kw_heap_t *h, uint32_t region, struct kw_heap_info *out)
{
    const struct kw_heap_region *r;
    uint32_t key, n = region == KW_HEAP_ALL ? 0u : region;

    memset(out, 0, sizeof(*out));
    key = kw_spin_lock(&h->lock);
    for (r = h->regions; r && n; r = r->next)
        n--;
    if (r) {
        out->base = (uintptr_t)r;
        do {
            out->size += r->size;
            kw_eng_walk(h, r, out);
            r = r->next;
        } while (r && region == KW_HEAP_ALL);
        out->least_free = out->free_bytes;
        if (region == KW_HEAP_ALL) {
            out->largest = kw_eng_largest(h, out->largest);
#if KW_CFG_MEM_STATS
            out->least_free = h->regions->least_free;
#endif
        }
    }
    kw_spin_unlock(&h->lock, key);
    return out->base ? KW_OK : KW_EINVAL;
}

#if KW_CFG_MEM_STATS
int kw_heap_marks(kw_heap_t *h, struct kw_heap_info *out)
{
    const struct kw_heap_region *r;
    uint32_t key;

    memset(out, 0, sizeof(*out));
    key = kw_spin_lock(&h->lock);
    for (r = h->regions; r; r = r->next)
        out->size += r->size;
    if (h->regions) {
        out->base = (uintptr_t)h->regions;
        out->free_bytes = h->free_bytes;
        out->least_free = h->regions->least_free;
    }
    kw_spin_unlock(&h->lock, key);
    return out->base ? KW_OK : KW_EINVAL;
}
#endif

/* ---- exports for loadable modules ------------------------------------------------------------------ */
#include <kw/kw_export.h>
KW_EXPORT_RULE(ipc, "nofollow kw_heap_region");
KW_EXPORT(ipc, kw_heap_overhead);
KW_EXPORT(ipc, kw_heap_init);
KW_EXPORT(ipc, kw_heap_add);
KW_EXPORT(ipc, kw_heap_alloc);
KW_EXPORT(ipc, kw_heap_free);
KW_EXPORT(ipc, kw_heap_alloc_aligned);
KW_EXPORT(ipc, kw_heap_resize);
KW_EXPORT(ipc, kw_heap_realloc);
KW_EXPORT(ipc, kw_heap_info);

/* kw-rtos heap: first-fit allocator with an address-ordered free list and
 * immediate coalescing. Payloads are 8-byte aligned. Allocation may block
 * until another thread frees memory. */
#include "kw_internal.h"

#define HEAP_ALIGN   8u
#define HEAP_USED    0xA110C8EDu
#define HEAP_FREE    0xF4EEB10Cu

struct hdr {
    uint32_t size;              /* whole block, header included */
    uint32_t tag;               /* HEAP_USED / HEAP_FREE: catches bad frees */
};

struct free_blk {
    struct hdr h;
    struct free_blk *next;      /* next free block at a higher address */
};

#define MIN_BLOCK ((uint32_t)((sizeof(struct free_blk) + HEAP_ALIGN - 1) & ~(HEAP_ALIGN - 1)))

int kw_heap_init(kw_heap_t *h, void *mem, uint32_t size)
{
    uintptr_t start = ((uintptr_t)mem + HEAP_ALIGN - 1) & ~(uintptr_t)(HEAP_ALIGN - 1);
    uintptr_t end = ((uintptr_t)mem + size) & ~(uintptr_t)(HEAP_ALIGN - 1);
    struct free_blk *b;

    if (!h || !mem || end <= start || end - start < MIN_BLOCK)
        return KW_EINVAL;
    kw_list_init(&h->waitq);
    b = (struct free_blk *)start;
    b->h.size = (uint32_t)(end - start);
    b->h.tag = HEAP_FREE;
    b->next = NULL;
    h->free_list = b;
    h->free_bytes = b->h.size;
    return KW_OK;
}

static void *alloc_locked(kw_heap_t *h, uint32_t need)
{
    struct free_blk **pp = (struct free_blk **)&h->free_list;
    struct free_blk *b;

    for (b = *pp; b; pp = &b->next, b = b->next) {
        if (b->h.size < need)
            continue;
        if (b->h.size - need >= MIN_BLOCK) {    /* split: keep the tail free */
            struct free_blk *rest = (struct free_blk *)((uint8_t *)b + need);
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
    return NULL;
}

void *kw_heap_alloc(kw_heap_t *h, uint32_t size, uint32_t timeout)
{
    uint32_t need;
    int timed = timeout != KW_FOREVER;
    kw_tick_t deadline;
    kw_key_t key;
    void *p;

    if (!size || size > 0x7FFFFFF0u)
        return NULL;
    need = (size + (uint32_t)sizeof(struct hdr) + HEAP_ALIGN - 1) & ~(HEAP_ALIGN - 1);
    if (need < MIN_BLOCK)
        need = MIN_BLOCK;

    key = kw_lock();
    deadline = kw_now_locked() + timeout;
    for (;;) {
        p = alloc_locked(h, need);
        if (p || timeout == KW_NO_WAIT || kw_port_in_isr() ||
            (timed && deadline <= kw_now_locked()))
            break;
        kw_wait_prepare_abs(&h->waitq, timed, deadline);
        (void)kw_wait_commit(key);
        key = kw_lock();
    }
    kw_unlock(key);
    return p;
}

void kw_heap_free(kw_heap_t *h, void *ptr)
{
    struct free_blk *b, *prev = NULL, *next;
    kw_key_t key;

    if (!ptr)
        return;
    b = (struct free_blk *)((uint8_t *)ptr - sizeof(struct hdr));
    key = kw_lock();
    if (b->h.tag != HEAP_USED) {        /* double free or corruption */
        kw_unlock(key);
        kw_fatal_hook(3, NULL);
        return;
    }
    for (next = (struct free_blk *)h->free_list; next && next < b;
         prev = next, next = next->next) { }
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
        h->free_list = b;
    }
    /* Any waiter may fit now: let them all retry. */
    while (!kw_list_empty(&h->waitq))
        kw_unblock(kw_waitq_first(&h->waitq), KW_OK);
    kw_unlock(key);
}

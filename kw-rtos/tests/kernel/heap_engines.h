/* The two engines of the heap side by side in one program, without locks and without a kernel. kernel/kw_heap_list.h and
 * kernel/kw_heap_tlsf.h have functions of the same names, so each is a part of its own source: heap_engine_list.c,
 * heap_engine_tlsf.c, both with heap_engine.inc. */
#ifndef HEAP_ENGINES_H
#define HEAP_ENGINES_H

#include <kw/kw.h>

struct heap_engine {
    const char *name;
    uint32_t block;                     /* bytes of administration per block */
    uint32_t overhead;                  /* KW_HEAP_OVERHEAD of an image with it */
    /* A region of the bytes from the first to the last multiple of 8. The caller keeps to the rules of kw_heap_add(). */
    void (*add)(kw_heap_t *h, void *mem, uint32_t size);
    void *(*alloc)(kw_heap_t *h, uint32_t size);
    void *(*aligned)(kw_heap_t *h, uint32_t align, uint32_t size);      /* align: above 8 */
    int (*free)(kw_heap_t *h, void *ptr);
    int (*resize)(kw_heap_t *h, void *ptr, uint32_t size, uint32_t *old);
    /* The largest free block, and what kw_heap_info() calls the largest request. */
    uint32_t (*largest)(kw_heap_t *h, uint32_t *request);
    /* Visits every block, free block and list. 0, or the line of heap_engine_*.c or heap_engine.inc that found a mistake.
     * *used: blocks in use. */
    int (*check)(kw_heap_t *h, uint32_t *used);
};
extern const struct heap_engine heap_list, heap_tlsf;

/* An assertion of the library has failed. Does not return. */
void heap_assert_failed(int line);

#endif

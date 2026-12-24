/* malloc(), free(), calloc() and realloc() of a program: code and memory of the program itself, so the heap ends with it and
 * a wild free() damages nothing but the program.
 *
 * In exactly ONE source file of the program:
 *     #define KW_HEAP_BYTES 2048           // size of the heap: a multiple of 8, at least 32
 *     #include <kw/heap_impl.h>
 * The other files include <stdlib.h>, where the four functions are described. A block costs 4 bytes more than asked for,
 * rounded up to a multiple of 8. The largest block is KW_HEAP_BYTES - 12 bytes.
 *
 * A program with several threads that use the heap also defines, before the include, KW_HEAP_LOCK() and KW_HEAP_UNLOCK():
 * statements that lock and unlock a mutex of the program. Without them only one thread may use the heap. Firmware code does
 * not use this file: its heap is kw_heap_alloc() of kw/kw.h. */
#ifndef KW_HEAP_IMPL_H
#define KW_HEAP_IMPL_H

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef KW_HEAP_BYTES
#error "define KW_HEAP_BYTES, the size of the heap in bytes, before you include kw/heap_impl.h"
#endif
#ifndef KW_HEAP_LOCK
#define KW_HEAP_LOCK()      ((void)0)
#define KW_HEAP_UNLOCK()    ((void)0)
#endif
_Static_assert(KW_HEAP_BYTES >= 32 && KW_HEAP_BYTES % 8 == 0 && KW_HEAP_BYTES <= 0x40000000,
               "KW_HEAP_BYTES: a multiple of 8, at least 32");

/* Word 0 is not used. A block is one word, its size in bytes with that word (a multiple of 8; bit 0: in use), and the bytes
 * the program sees. Blocks start at word 1, so those bytes start at a multiple of 8. They follow each other without a gap to
 * the last word, which stays 0 and ends every walk. */
static uint32_t kw_heap_w[KW_HEAP_BYTES / 4] __attribute__((aligned(8)));

void *malloc(size_t n)
{
    uint32_t *b, *next, need;
    void *p = NULL;

    if (n < KW_HEAP_BYTES) {
        need = ((uint32_t)n + 11u) & ~7u;
        KW_HEAP_LOCK();
        if (kw_heap_w[1] == 0)                  /* first call: one free block */
            kw_heap_w[1] = KW_HEAP_BYTES - 8u;
        for (b = &kw_heap_w[1]; *b != 0; b += (*b & ~1u) / 4u) {
            if (*b & 1u)
                continue;
            while (next = b + *b / 4u, *next != 0 && !(*next & 1u))
                *b += *next;                    /* free() leaves the joining of neighbours to this walk */
            if (*b >= need) {
                if (*b != need) {
                    b[need / 4u] = *b - need;
                    *b = need;
                }
                *b |= 1u;
                p = b + 1;
                break;
            }
        }
        KW_HEAP_UNLOCK();
    }
    if (!p)
        errno = ENOMEM;
    return p;
}

void free(void *p)
{
    if (p) {
        KW_HEAP_LOCK();
        ((uint32_t *)p)[-1] &= ~1u;
        KW_HEAP_UNLOCK();
    }
}

void *calloc(size_t n, size_t size)
{
    void *p;

    n = size == 0 || n <= KW_HEAP_BYTES / size ? n * size : KW_HEAP_BYTES;      /* too much: malloc() refuses it, sets errno */
    p = malloc(n);
    return p ? memset(p, 0, n) : NULL;
}

void *realloc(void *p, size_t n)
{
    uint32_t old;
    void *q = malloc(n);

    if (p && q) {
        old = (((uint32_t *)p)[-1] & ~1u) - 4u; /* bytes of the old block */
        memcpy(q, p, n < old ? n : old);
        free(p);
    }
    return q;
}

#endif /* KW_HEAP_IMPL_H */

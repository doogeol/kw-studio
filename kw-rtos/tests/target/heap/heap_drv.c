/* A module of kind driver that uses kw_malloc() and leaves blocks behind: the loader frees them at the unload. */
#include <string.h>
#include <kw/kw.h>
#include <kw/kw_module.h>

static uint8_t *kept;

static int init(void)
{
    uint8_t *p = (uint8_t *)kw_malloc(100), *q = (uint8_t *)kw_calloc(10, 10), *r;
    uint32_t i;

    if (!p || !q || (((uintptr_t)p | (uintptr_t)q) & 7u))
        return -101;
    for (i = 0; i < 100u; i++) {
        p[i] = (uint8_t)i;
        if (q[i])
            return -102;
    }
    r = (uint8_t *)kw_realloc(p, 3000);                 /* q lies behind it: it moves */
    if (!r)
        return -103;
    for (i = 0; i < 100u; i++)
        if (r[i] != (uint8_t)i)
            return -104;
    if (kw_realloc(r, 0x7FFFFFFFu) || r[99] != 99 || kw_realloc(r, 2900) != r)
        return -105;
    kw_free(q);
    for (i = 8; i <= 1024u; i *= 2u) {
        q = (uint8_t *)kw_malloc_aligned(i, 20);
        if (!q || ((uintptr_t)q & (i - 1u)))
            return -106;
        memset(q, 0xFF, 20);
        if (i == 64u) {
            q = (uint8_t *)kw_realloc(q, 300);          /* in place or not, it stays a block of this module */
            if (!q || q[19] != 0xFF)
                return -107;
        }
        if (i & 0x550u)                                 /* the others stay in use */
            kw_free(q);
    }
    if (kw_malloc(0) || kw_calloc(0x10000, 0x10000) || kw_realloc(NULL, 0))
        return -108;
    kw_free(NULL);
    kept = r;
    return 0;
}

static void done(void)
{
    kept[0]++;                                          /* still its own */
}

KW_MODULE("heap_drv", 1, init, done);

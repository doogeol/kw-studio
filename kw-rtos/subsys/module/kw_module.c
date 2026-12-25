/* kw-rtos loadable modules: streaming loader, fix-up units, registry and program threads (kw/kw_module.h).
 *
 * A file comes from outside the chip. All its numbers have 16 bits and are checked before they are used, so no sum here
 * can overflow; nothing of the file runs before its CRC is known to be right. */
#include <string.h>
#include <kw/kw_module.h>
#include <kw/kw_export.h>
#include <kw/kw_arch.h>             /* kw_arch_code_sync() */
#include <kw/crc.h>
#include <kw/log.h>                 /* kw_log_purge_range(); this file writes no messages */
#if KW_CFG_SHELL
#include <kw/kw_shell.h>            /* kw_shell_purge() */
#endif
#if KW_CFG_WORKQ
#include <kw/kw_work.h>             /* kw_work_purge_range() */
#endif
#if KW_CFG_TRIG
#include <kw/kw_trig.h>             /* kw_trig_purge_range() */
#endif
#if KW_CFG_DRIVER_MODEL
#include <kw/device.h>              /* kw_driver_unregister_range(), kw_dev_cb_purge(), kw_dev_purge() */
#endif
#if KW_CFG_FS
#include <kw/kw_fs.h>               /* kw_fs_purge() */
#endif
#if KW_CFG_SUPERVISE
#include <kw/supervise.h>           /* kw_sup_purge_range() */
#endif

/* The first four bytes of a file that this firmware can load. */
#define MAGIC      ((uint32_t)'K' | (uint32_t)'W' << 8 | (uint32_t)KW_MOD_ABI << 16 | (uint32_t)KW_CPU_KIND << 24)
#define APP_PRIO   (KW_CFG_MOD_APP_PRIO == 255 ? KW_PRIO_LOWEST - 2 : KW_CFG_MOD_APP_PRIO)
#define KILL_TICKS KW_MS(KW_CFG_MOD_KILL_WAIT_MS)
#define ARGS_LEAVE 128u             /* stack bytes that the arguments of a program must leave */

_Static_assert(APP_PRIO >= 0 && APP_PRIO < KW_CFG_PRIO_LEVELS, "KW_CFG_MOD_APP_PRIO");
_Static_assert(sizeof(kw_mod_header_t) == KW_MOD_HDR_SIZE, "file header");
_Static_assert(sizeof(kw_thread_t) % 8u == 0, "the image follows the thread object");

#if KW_CPU_KIND == KW_CPU_KIND_HOST
uintptr_t kw_mod_host_fn(uint32_t index);       /* supplied by the test: the image holds no code of the host */
#endif

#if KW_CFG_SYS_HEAP
/* In front of every block that a module has from kw_mod_malloc(). `link`: address of the pointer that leads here, and two
 * marks in its lowest bits. */
struct blk {
    struct blk *next;
    uintptr_t link;
};
#define BLK_LEAD  1u    /* alignment above 8: the word in front holds the bytes from the start of the heap block to the memory */
#define BLK_HELD  2u    /* the module is being released: the block stays until release() frees it */
#define BLK_MARKS (BLK_LEAD | BLK_HELD)
_Static_assert(sizeof(struct blk) % 8u == 0, "the memory follows");
#endif

/* A module has one block of the heap of the loader:
 *   [struct kw_mod][kw_thread_t, programs only][padding to 1 << align][image][bss][stack] */
struct kw_mod {
    struct kw_mod *next;
    uintptr_t fn;                   /* driver: exit() or 0; program: main() */
    uint32_t size;                  /* of the whole block */
    int32_t exit_code;
    uint16_t version;
    uint16_t refs;
    uint8_t type;
    uint8_t state;                  /* ST_xxx */
    uint8_t flags;                  /* F_xxx */
    uint8_t align;
    char name[KW_MOD_NAME_LEN];
#if KW_CFG_SYS_HEAP
    struct blk *blocks __attribute__((aligned(8)));     /* of kw_mod_malloc(), newest first */
#endif
};
_Static_assert(sizeof(struct kw_mod) % 8u == 0, "the thread object follows");

/* BUSY: one thread is loading or releasing the module; only that thread changes the entry or frees the block. LIVE:
 * loaded; a program may have ended. STUCK: unloaded, but something of it may still run: the block is kept. The values are
 * those of kw_mod_status_t.state: kw_mod_list() copies them. */
enum { ST_LIVE = KW_MOD_STATE_LIVE, ST_STUCK = KW_MOD_STATE_STUCK, ST_BUSY = KW_MOD_STATE_BUSY };
#define F_DETACH 1u                 /* kw_mod_reap() releases it when its main thread has ended */
#define F_RETRY  2u                 /* STUCK: the kw_mod_reap() that is running has still to try it */
#define F_HELD   4u                 /* being released: kw_mod_malloc() refuses, its blocks are BLK_HELD */
#define F_START  8u                 /* kw_mod_load_end() still uses the entry, LIVE or not: nobody else may release it */

struct app_args {                   /* at the top of the stack of a program */
    int argc;
    char *argv[];                   /* argc + 1 entries, the last one NULL */
};

static struct {
    struct kw_mod *list;            /* newest first */
    kw_spinlock_t lock;             /* the list, and state, refs, flags and exit_code of its entries */
    uint32_t key;                   /* of the holder of the lock */
    kw_heap_t heap;                 /* the arena of kw_mod_init() */
#if KW_CFG_SYS_HEAP
    uint32_t system;                /* not 0: the blocks come from the system heap */
#endif
} g;
#if KW_CFG_SYS_HEAP
#define HEAP (g.system ? &kw_sys_heap : &g.heap)
#else
#define HEAP (&g.heap)
#endif

#define THREAD(m)   ((kw_thread_t *)(void *)((m) + 1))
/* Bytes of image and bss in the block. */
#define MEM(h)      ((4u * ((uint32_t)(h)->image_words + (h)->bss_words) + 7u) & ~7u)

static __attribute__((noinline)) void lock(void)
{
    uint32_t key = kw_spin_lock(&g.lock);

    g.key = key;
}

static __attribute__((noinline)) void unlock(void)
{
    kw_spin_unlock(&g.lock, g.key);
}

/* Bytes in front of the image, without its alignment. */
static uint32_t head_size(uint32_t type)
{
    return (uint32_t)(sizeof(struct kw_mod) + (type == KW_MOD_APP ? sizeof(kw_thread_t) : 0u));
}

static uint8_t *image(const struct kw_mod *m)
{
    uintptr_t a = (uintptr_t)1 << m->align;

    return (uint8_t *)(((uintptr_t)m + head_size(m->type) + a - 1u) & ~(a - 1u));
}

int kw_mod_init(void *mem, uint32_t size)
{
    if (g.list)
        return KW_EBUSY;
#if KW_CFG_SYS_HEAP
    g.system = !mem && !size;
    if (g.system)
        return KW_OK;
#endif
    return mem || size ? kw_heap_init(&g.heap, mem, size) : KW_EINVAL;
}

uint32_t kw_mod_free_bytes(void)
{
    return HEAP->free_bytes;
}

#if KW_CFG_MEM_STATS
kw_heap_t *kw_mod_arena(void)
{
#if KW_CFG_SYS_HEAP
    if (g.system)
        return NULL;
#endif
    return g.heap.regions ? &g.heap : NULL;
}
#endif

/* ---- registry -------------------------------------------------------------- */
static struct kw_mod *find(const char *name)            /* lock held */
{
    struct kw_mod *m;

    for (m = g.list; m; m = m->next)
        if (strncmp(m->name, name, KW_MOD_NAME_LEN) == 0)
            break;
    return m;
}

static int inside(const struct kw_mod *m, const void *addr)
{
    return (uintptr_t)addr - (uintptr_t)m < m->size;
}

static struct kw_mod *by_addr(const void *addr)         /* lock held */
{
    struct kw_mod *m;

    for (m = g.list; m && !inside(m, addr); m = m->next) { }
    return m;
}

static void set_state(struct kw_mod *m, uint8_t state)
{
    lock();
    m->state = state;
    unlock();
}

/* A program whose main thread is dead. It may still be on its core: release() makes sure. */
static int ended(struct kw_mod *m)
{
    return m->type == KW_MOD_APP && THREAD(m)->state == KW_THREAD_DEAD;
}

/* Remove what leads into [lo, hi) and end the threads there. Supervision goes first, then drivers and callbacks, because they
 * start work; the threads go last, because they may register something. Returns 0 if nothing in the range was alive. A
 * cancelled callback counts: it may have been on its way. */
static uint32_t purge_range(uintptr_t lo, uintptr_t hi)
{
    uint32_t alive = 0;

#if KW_CFG_SUPERVISE
    (void)kw_sup_purge_range(lo, hi);       /* before its threads end: a client that is gone would reset the system */
#endif
#if KW_CFG_DRIVER_MODEL
    alive += kw_driver_unregister_range((const void *)lo, (const void *)hi) != KW_OK;
    alive += kw_dev_cb_purge(lo, hi);
#endif
#if KW_CFG_SHELL
    kw_shell_purge(lo, hi);
#endif
    (void)kw_timer_purge_range(lo, hi);
#if KW_CFG_TRIG
    alive += kw_trig_purge_range(lo, hi) < 0;       /* before the work: a trigger submits some */
#endif
#if KW_CFG_WORKQ
    alive += kw_work_purge_range(lo, hi) < 0;
#endif
    return alive + kw_thread_scan_range(lo, hi, 1u);
}

#if KW_CFG_SYS_HEAP
/* Bytes from the start of the heap block to the memory of the module. */
static uint32_t lead_of(const struct blk *b)
{
    return b->link & BLK_LEAD ? ((const uint32_t *)(const void *)b)[-1] : (uint32_t)sizeof(*b);
}

static struct blk **link_of(const struct blk *b)
{
    return (struct blk **)(b->link & ~(uintptr_t)BLK_MARKS);
}

/* `b` is in the list of a module, so it is neither free nor a block of somebody else. Lock held. */
static int listed(const struct blk *b)
{
    struct blk **link = link_of(b);

    return link && *link == b;
}

/* The block to which *pp leads, or NULL at the end of the list and where the module has written over it. */
static struct blk *follow(struct blk **pp)
{
    return *pp && link_of(*pp) == pp ? *pp : NULL;
}

static struct blk *first_block(struct kw_mod *m) { return follow(&m->blocks); }
static struct blk *next_block(struct blk *b) { return follow(&b->next); }

/* The address behind the memory of the block. No block can grow to that size: the call only tells what this one holds. */
static uintptr_t block_end(struct blk *b)
{
    uint8_t *start = (uint8_t *)(b + 1) - lead_of(b);
    uint32_t size = 0;

    (void)kw_heap_resize(&kw_sys_heap, start, 0xFFFFFFFFu, &size);
    return (uintptr_t)start + size;
}

/* From now on the module gets nothing more from kw_mod_malloc(), and what it has stays as it is whatever it still calls: no
 * object of somebody else can come to lie in memory that purge() has just taken for the module's. */
static void hold_blocks(struct kw_mod *m)
{
    struct blk *b;

    lock();
    m->flags |= F_HELD;
    for (b = first_block(m); b; b = next_block(b))
        b->link |= BLK_HELD;
    unlock();
}
#endif

/* One pass of the unload, over all memory of the module: its block, and what it has from kw_mod_malloc(), where a thread, a
 * timer or an open file can lie as well. 0: nothing of the module was alive. */
static uint32_t purge(struct kw_mod *m)
{
    uint32_t alive = purge_range((uintptr_t)m, (uintptr_t)m + m->size);
#if KW_CFG_SYS_HEAP
    struct blk *b;

    for (b = first_block(m); b; b = next_block(b))
        alive += purge_range((uintptr_t)(b + 1), block_end(b));
#endif
    return alive;
}

/* `m` is BUSY and belongs to this thread; no lock is held. Free the block, or keep it (STUCK) if something of it still
 * runs after `ticks`. The block goes only after two passes in a row that found nothing alive: what a thread registered
 * just before it ended must not stay behind. */
static int release(struct kw_mod *m, uint32_t ticks)
{
#if KW_CFG_DRIVER_MODEL || KW_CFG_FS || KW_CFG_SUPERVISE || KW_CFG_LOG_LEVEL > 0
    uintptr_t lo = (uintptr_t)m, hi = lo + m->size;
#endif
    uint32_t alive = 1, before;
    struct kw_mod **pp;
#if KW_CFG_SYS_HEAP
    struct blk *b;

    hold_blocks(m);
#endif

    do {
        before = alive;
        alive = purge(m);
        if (alive) {
            if (!ticks--) {
                set_state(m, ST_STUCK);
                return KW_ETIMEOUT;
            }
            (void)kw_thread_sleep(1);
        }
    } while (alive | before);
    /* Nobody is left who could use them: device references and open files that the module did not give back. The file
     * system would follow its list of open files into the memory of the module. A reference has the block as its owner. */
#if KW_CFG_DRIVER_MODEL
    (void)kw_dev_purge(lo, hi);
#endif
#if KW_CFG_FS
    (void)kw_fs_purge(lo, hi);
#if KW_CFG_SYS_HEAP
    for (b = first_block(m); b; b = next_block(b))
        (void)kw_fs_purge((uintptr_t)(b + 1), block_end(b));
#endif
#endif
#if KW_CFG_SUPERVISE
    (void)kw_sup_purge_range(lo, hi);       /* what a client is called is a constant of the image */
#endif
    /* Records whose text lies in the module. Not earlier: a dying thread still logs. */
#if KW_CFG_LOG_LEVEL > 0
    kw_log_purge_range(lo, hi);
#if KW_CFG_SYS_HEAP
    for (b = first_block(m); b; b = next_block(b))
        kw_log_purge_range((uintptr_t)(b + 1), block_end(b));       /* the object of a thread may lie there */
#endif
#endif
    lock();
    for (pp = &g.list; *pp != m; pp = &(*pp)->next) { }
    *pp = m->next;
    unlock();
#if KW_CFG_SYS_HEAP
    while ((b = first_block(m)) != NULL) {              /* what the module has not given back */
        b->link &= ~(uintptr_t)BLK_HELD;
        kw_mod_free(b + 1);
    }
    if (m->blocks)                  /* the module has written over the list: the blocks from here on are lost */
        kw_fatal_hook(3, NULL);
#endif
    kw_heap_free(HEAP, m);
    return KW_OK;
}

void kw_mod_reap(void)
{
    const void *self = kw_thread_self();    /* a thread cannot release the block it lives in */
    struct kw_mod *m;
    int stuck;

    lock();
    for (m = g.list; m; m = m->next)
        if (m->state == ST_STUCK)
            m->flags |= F_RETRY;
    do {                                                /* lock held */
        stuck = 0;
        for (m = g.list; m; m = m->next) {
            stuck = m->state == ST_STUCK;
            if (!inside(m, self) &&
                (stuck ? m->flags & F_RETRY
                       : m->state == ST_LIVE && (m->flags & (F_DETACH | F_START)) == F_DETACH && !m->refs && ended(m)))
                break;
        }
        if (m) {
            m->flags &= (uint8_t)~F_RETRY;
            m->state = ST_BUSY;
            unlock();
            (void)release(m, stuck ? 0u : KILL_TICKS);
            lock();                                     /* the list may have changed: from the start */
        }
    } while (m);
    unlock();
}

/* ---- streaming loader ------------------------------------------------------ */
void kw_mod_load_begin(kw_mod_loader_t *ld)
{
    memset(ld, 0, sizeof(*ld));
}

/* The header is complete: check it and get the block. Until kw_mod_load_end() lists the block, only `ld` leads to it. */
static int header_done(kw_mod_loader_t *ld)
{
    const kw_mod_header_t *h = &ld->hdr;
    uint32_t magic, size = 0;
    struct kw_mod *m;

    memcpy(&magic, h, 4);
    if (magic != MAGIC || h->flags)
        return (uint16_t)magic == (uint16_t)MAGIC ? KW_EVERSION : KW_ENOEXEC;
    if (h->image_words == 0 || h->image_words > KW_MOD_MAX_WORDS ||
        h->text_words > h->image_words || h->entry >= 2u * h->text_words ||
        h->align < 3u || h->align > 5u)
        return KW_ENOEXEC;
    if (h->type == KW_MOD_APP) {
        if (h->stack_words < KW_MOD_MIN_STACK / 4u || (h->stack_words & 3u))
            return KW_ENOEXEC;
        if (h->prio != KW_MOD_PRIO_DEFAULT && h->prio >= KW_CFG_PRIO_LEVELS)
            return KW_EINVAL;
        size = 4u * h->stack_words;
    } else if (h->type != KW_MOD_DRIVER ||
               (h->exit != KW_MOD_NO_EXIT && h->exit >= 2u * h->text_words)) {
        return KW_ENOEXEC;
    }
    /* The heap returns multiples of 8, the image may want more. Below 1 MiB, whatever the header says. */
    size += head_size(h->type) + (1u << h->align) - 8u + MEM(h);
    m = (struct kw_mod *)kw_heap_alloc(HEAP, size, KW_NO_WAIT);
    if (!m)
        return KW_ENOMEM;
    memset(m, 0, head_size(h->type));
    m->size = size;
    m->type = h->type;
    m->align = h->align;
    m->state = ST_BUSY;
    ld->mod = m;
    ld->cur = (uint32_t)(uintptr_t)image(m);
    return KW_OK;
}

/* One fix-up unit. */
static int unit(kw_mod_loader_t *ld, uint32_t u)
{
    uint32_t index = u & 0x7FFFu, w;
    uint32_t *p;

    if (index >= ld->hdr.image_words)
        return KW_ENOEXEC;
    p = (uint32_t *)(void *)image(ld->mod) + index;
    w = *p;
    if (u & 0x8000u) {                  /* import: the word holds the key */
        ld->cur = kw_export_find(w | 1u);
        if (!ld->cur && (w & 1u) && !ld->miss)
            ld->miss = w;               /* reported at the end: a damaged key looks the same until the CRC is known */
        w = 0;
    }
    *p = w + ld->cur;
    return KW_OK;
}

/* ld->pos alone says what the next byte is: header, name, image, units, CRC, excess. The first three are copied in pieces
 * as large as they come; units take a byte per turn, and their first one stands at an even position. */
int kw_mod_load_write(kw_mod_loader_t *ld, const void *data, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)data;

    if (ld->error)
        return ld->error;
    ld->crc = kw_crc32(ld->crc, p, len);
    while (len) {
        uint32_t pos = ld->pos, n = 1, end = KW_MOD_HDR_SIZE;
        uint8_t *dst = (uint8_t *)&ld->hdr;             /* where the byte at `start` of the file goes */
        uint32_t start = 0;

        if (pos >= end) {                               /* the name goes to the registry entry */
            start = end;
            end += KW_MOD_NAME_LEN;
            dst = (uint8_t *)ld->mod->name;
        }
        if (pos >= end) {                               /* the image to its place */
            start = end;
            end += 4u * ld->hdr.image_words;
            dst = image(ld->mod);
        }
        if (pos < end) {
            n = end - pos < len ? end - pos : len;
            memcpy(dst + (pos - start), p, n);
            if (pos + n == KW_MOD_HDR_SIZE && (ld->error = (int16_t)header_done(ld)) != KW_OK)
                break;
        } else if (pos < (end += 2u * ld->hdr.unit_count)) {
            if (!(pos & 1u))
                ld->half = *p;
            else if ((ld->error = (int16_t)unit(ld, ld->half | (uint32_t)*p << 8)) != KW_OK)
                break;
        } else if (pos >= end + 4u) {
            ld->error = KW_ENOEXEC;                     /* longer than it claims */
            break;
        }
        ld->pos = pos + n;
        p += n;
        len -= n;
    }
    return ld->error;
}

static uintptr_t fn_addr(const struct kw_mod *m, uint32_t halfwords)
{
#if KW_CPU_KIND == KW_CPU_KIND_HOST
    (void)m;
    return kw_mod_host_fn(halfwords);
#else
    return (uintptr_t)(image(m) + 2u * halfwords) + KW_CPU_KIND_IS_THUMB(KW_CPU_KIND);
#endif
}

/* Main thread of a program. */
static void app_entry(void *arg)
{
    struct app_args *a = (struct app_args *)arg;
    struct kw_mod *m = (struct kw_mod *)(void *)(a->argv[0] - offsetof(struct kw_mod, name));

    /* LIVE before main(): the thread that loads it may get its core back only when the program waits. Without F_START
     * that thread has said so itself, and by now the program may be on its way out. */
    lock();
    if (m->flags & F_START)
        m->state = ST_LIVE;
    unlock();
    kw_mod_exit(((int (*)(int, char **))m->fn)(a->argc, a->argv));
}

/* Run the module: `m` is listed and BUSY, no lock is held. */
static int start(struct kw_mod *m, const kw_mod_header_t *h, int argc, char *const argv[])
{
    uint8_t *stack = image(m) + MEM(h), *p;
    uint32_t avail = 4u * h->stack_words, need, n;
    struct app_args *a;

    if (h->type == KW_MOD_DRIVER) {
        int r = ((int (*)(void))fn_addr(m, h->entry))();

        return r > 0 ? KW_EINVAL : r;
    }
    /* The argument vector lies at the top of the stack, the strings below it. */
    if ((uint32_t)argc >= avail)        /* also a negative one; `need` cannot overflow behind this */
        return KW_EINVAL;
    need = (uint32_t)(sizeof(*a) + ((uint32_t)argc + 2u) * sizeof(char *));
    if (need + 15u + ARGS_LEAVE > avail)
        return KW_EINVAL;
    p = (uint8_t *)(((uintptr_t)stack + avail - need) & ~(uintptr_t)15);
    a = (struct app_args *)(void *)p;
    a->argc = argc + 1;
    a->argv[0] = m->name;
    a->argv[argc + 1] = NULL;
    for (; argc > 0; argc--) {
        n = (uint32_t)strlen(argv[argc - 1]) + 1u;
        if ((uint32_t)(p - stack) < ARGS_LEAVE || (uint32_t)(p - stack) - ARGS_LEAVE < n)
            return KW_EINVAL;
        p -= n;
        a->argv[argc] = (char *)memcpy(p, argv[argc - 1], n);
    }
    n = (uint32_t)(((uintptr_t)p & ~(uintptr_t)15) - (uintptr_t)stack);
    return kw_thread_create(THREAD(m), m->name, app_entry, a, stack, n,
                            h->prio == KW_MOD_PRIO_DEFAULT ? (uint8_t)APP_PRIO : h->prio, KW_AFFINITY_ANY);
}

int kw_mod_load_end(kw_mod_loader_t *ld, uint32_t flags, int argc, char *const argv[])
{
    const kw_mod_header_t *h = &ld->hdr;
    struct kw_mod *m = ld->mod;
    int r = ld->error;

    if (r == KW_OK && !(flags & KW_MOD_COMMIT))
        r = KW_EINVAL;
    if (r == KW_OK && (!m || ld->crc != KW_MOD_CRC_GOOD ||
                       ld->pos != KW_MOD_HDR_SIZE + KW_MOD_NAME_LEN + 4u * h->image_words + 2u * h->unit_count + 4u ||
                       m->name[KW_MOD_NAME_LEN - 1] || !m->name[0]))
        r = KW_ENOEXEC;                 /* truncated or damaged */
    if (r == KW_OK && ld->miss)
        r = KW_ENOSYM;
    if (r == KW_OK) {
        memset(image(m) + 4u * h->image_words, 0, 4u * h->bss_words);
        m->version = h->version;
        m->exit_code = KW_MOD_KILLED;
        m->flags = flags & KW_MOD_DETACH ? F_DETACH | F_START : F_START;
        m->fn = h->type == KW_MOD_APP ? fn_addr(m, h->entry) :
                h->exit != KW_MOD_NO_EXIT ? fn_addr(m, h->exit) : 0u;
        kw_arch_code_sync(image(m), 4u * h->image_words);
        lock();                         /* m->state is ST_BUSY since the allocation */
        if (find(m->name)) {
            r = KW_EEXIST;
        } else {
            m->next = g.list;
            g.list = m;
            ld->mod = NULL;             /* the registry owns it now */
        }
        unlock();
        if (r == KW_OK) {
            r = start(m, h, argc, argv);
            lock();
            m->flags &= (uint8_t)~F_START;
            if (r == KW_OK)
                m->state = ST_LIVE;
            unlock();                   /* from here on another thread may release it */
            if (r != KW_OK)
                (void)release(m, KILL_TICKS);
        }
    }
    kw_heap_free(HEAP, ld->mod);
    ld->mod = NULL;
    ld->error = (int16_t)(r ? r : KW_EINVAL);   /* the loader object is used up */
    return r;
}

int kw_mod_load(const void *file, uint32_t size, int argc, char *const argv[])
{
    kw_mod_loader_t ld;

    kw_mod_reap();                  /* what has ended must not cause KW_ENOMEM */
    kw_mod_load_begin(&ld);
    (void)kw_mod_load_write(&ld, file, size);
    return kw_mod_load_end(&ld, KW_MOD_COMMIT, argc, argv);
}

/* ---- unload, wait, pin, list ------------------------------------------------ */
/* Called with the lock held, returns without it. m may be NULL. */
static int unload(struct kw_mod *m)
{
    uint8_t was = ST_BUSY;
    int r = KW_OK;

    if (!m || inside(m, kw_thread_self())) {
        r = KW_EINVAL;
    } else if (m->refs || m->state == ST_BUSY || (m->flags & F_START) ||
               (m->state == ST_LIVE && m->type == KW_MOD_DRIVER && !m->fn)) {
        r = KW_EBUSY;
    } else {
        was = m->state;
        m->state = ST_BUSY;             /* new pins fail from here on */
    }
    unlock();
    if (r != KW_OK)
        return r;
    if (was == ST_LIVE) {               /* on the way out of STUCK exit() has been called before */
#if KW_CFG_DRIVER_MODEL
        if (kw_driver_unregister_range(m, (const uint8_t *)m + m->size) != KW_OK) {
            set_state(m, ST_LIVE);      /* a device or the lock of its class is in use: exit() could not refuse */
            return KW_EBUSY;
        }
#endif
        if (m->type == KW_MOD_DRIVER)
            ((void (*)(void))m->fn)();
    }
    return release(m, KILL_TICKS);
}

int kw_mod_unload(const char *name)
{
    lock();
    return unload(find(name));
}

int kw_mod_unload_base(const void *base)
{
    struct kw_mod *m = (struct kw_mod *)(uintptr_t)base;        /* the pin of the caller keeps it */
    uint32_t ticks = KILL_TICKS;

    for (;;) {
        /* Whoever waits for the program has a pin, too, and gives it back when the main thread is dead. */
        if (m->type == KW_MOD_APP)
            (void)kw_thread_scan_range((uintptr_t)m, (uintptr_t)m + m->size, 1u);
        lock();
        if (m->refs == 1u || !ticks) {
            m->refs--;
            return unload(m);           /* KW_EBUSY if there is still another pin */
        }
        unlock();
        ticks--;
        (void)kw_thread_sleep(1);
    }
}

/* One pin more; lock held. A pin needs LIVE, and leaving LIVE needs refs == 0, both under the lock. */
static int pin(struct kw_mod *m)
{
    if (m->state != ST_LIVE || m->refs == UINT16_MAX)
        return KW_EBUSY;
    m->refs++;
    return KW_OK;
}

int kw_mod_wait(const char *name, int *code, uint32_t timeout)
{
    struct kw_mod *m;
    int r = KW_EINVAL;

    lock();
    m = find(name);
    if (m && m->type == KW_MOD_APP && !inside(m, kw_thread_self()) && pin(m) == KW_OK)
        r = KW_OK;
    unlock();
    if (r != KW_OK)
        return r;
    r = kw_thread_join(THREAD(m), timeout);
    lock();
    m->refs--;
    if (r == KW_OK) {
        if (code)
            *code = m->exit_code;
        m->flags |= F_DETACH;           /* its code has been read */
    }
    unlock();
    if (r == KW_OK)
        kw_mod_reap();
    return r;
}

int kw_mod_ref(const void *addr, int delta)
{
    struct kw_mod *m;
    int r = KW_EINVAL;

    lock();
    m = by_addr(addr);
    if (m && delta == 1) {
        r = pin(m);
    } else if (m && delta == -1 && m->refs) {
        m->refs--;
        r = KW_OK;
    }
    unlock();
    return r;
}

const void *kw_mod_base(const void *addr)
{
    const struct kw_mod *m;

    lock();
    m = by_addr(addr);                  /* in every state: the driver core asks while init() and exit() run, too */
    unlock();
    return m;
}

/* The module that has `addr` in its block or in a block of kw_mod_malloc(). Lock held. */
static const struct kw_mod *owner_of(const void *addr)
{
    const struct kw_mod *m = by_addr(addr);

#if KW_CFG_SYS_HEAP
    struct kw_mod *n;
    struct blk *b;

    for (n = g.list; n && !m; n = n->next)
        for (b = first_block(n); b && !m; b = next_block(b))
            if ((uintptr_t)addr - (uintptr_t)(b + 1) < block_end(b) - (uintptr_t)(b + 1))
                m = n;
#endif
    return m;
}

const void *kw_mod_thread_base(const kw_thread_t *t)
{
    const struct kw_mod *m;

    lock();
    m = owner_of(t);
    if (!m)
        m = owner_of(t->stack_base);
    unlock();
    return m;
}

void kw_mod_exit(int code)
{
    const kw_thread_t *self = kw_thread_self();
    struct kw_mod *m;

    lock();
    m = by_addr(self);
    if (m && self == THREAD(m))     /* another thread of the program ends alone: its code is nobody's */
        m->exit_code = code;
    unlock();
    kw_thread_exit();
}

uint32_t kw_mod_list(kw_mod_status_t *buf, uint32_t max)
{
    struct kw_mod *m;
    uint32_t n = 0;

    lock();
    for (m = g.list; m && n < max; m = m->next, n++) {
        memcpy(buf[n].name, m->name, KW_MOD_NAME_LEN);
        buf[n].base = image(m);
        buf[n].size = m->size;
        buf[n].exit_code = m->exit_code;
        buf[n].version = m->version;
        buf[n].refs = m->refs;
        buf[n].type = m->type;
        buf[n].state = m->state == ST_LIVE && ended(m) ? KW_MOD_STATE_EXITED : m->state;
    }
    unlock();
    return n;
}

/* ---- kw_malloc() for modules ------------------------------------------------ */
#if KW_CFG_SYS_HEAP
/* Interrupts stay masked from the heap to the list and back: a thread that is ended between the two would leave a block
 * that nobody knows. */
static void *mod_alloc(uint32_t align, uint32_t size, const void *self)
{
    uint32_t lead = (uint32_t)sizeof(struct blk), key;
    struct kw_mod *m;
    struct blk *b;
    uint8_t *p;

    if (align > 8u)
        lead = align < 2u * lead ? 2u * lead : align;
    if (!size || size > 0x3FFFFFFFu || !align || align > 0x20000000u || (align & (align - 1u)))
        return NULL;
    key = kw_irq_lock();
    p = (uint8_t *)(align > 8u ? kw_heap_alloc_aligned(&kw_sys_heap, align, lead + size) :
                                 kw_heap_alloc(&kw_sys_heap, lead + size, KW_NO_WAIT));
    if (p) {
        b = (struct blk *)(void *)(p + lead) - 1;
        lock();
        m = by_addr(self);
        if (m && (m->flags & F_HELD))
            m = NULL;
        if (m) {
            b->next = m->blocks;
            b->link = (uintptr_t)&m->blocks;
            if (b->next)
                b->next->link = (uintptr_t)&b->next | (b->next->link & BLK_MARKS);
            if (align > 8u) {
                b->link |= BLK_LEAD;
                ((uint32_t *)(void *)b)[-1] = lead;
            }
            m->blocks = b;
        }
        unlock();
        if (!m)
            kw_heap_free(&kw_sys_heap, p);
        p = m ? p + lead : NULL;
    }
    kw_irq_unlock(key);
    return p;
}

void *kw_mod_malloc(uint32_t size, const void *self)
{
    return mod_alloc(8, size, self);
}

void *kw_mod_malloc_aligned(uint32_t align, uint32_t size, const void *self)
{
    return mod_alloc(align, size, self);
}

void *kw_mod_calloc(uint32_t n, uint32_t size, const void *self)
{
    uint64_t bytes = (uint64_t)n * size;
    void *p = bytes >> 32 ? NULL : mod_alloc(8, (uint32_t)bytes, self);

    if (p)
        memset(p, 0, (uint32_t)bytes);
    return p;
}

void kw_mod_free(void *ptr)
{
    struct blk *b = (struct blk *)ptr - 1, **link;
    uint32_t key, lead;

    if (!ptr)
        return;
    key = kw_irq_lock();
    lock();
    link = link_of(b);
    if (!listed(b) || (b->link & BLK_HELD)) {
        lead = b->link & BLK_HELD;
        unlock();
        kw_irq_unlock(key);
        if (!lead)                          /* freed before, or not a block of a module */
            kw_fatal_hook(3, NULL);
        return;
    }
    lead = lead_of(b);
    *link = b->next;
    if (b->next)
        b->next->link = (uintptr_t)link | (b->next->link & BLK_MARKS);
    b->link = 0;
    unlock();
    kw_heap_free(&kw_sys_heap, (uint8_t *)ptr - lead);
    kw_irq_unlock(key);
}

void *kw_mod_realloc(void *ptr, uint32_t size, const void *self)
{
    struct blk *b = (struct blk *)ptr - 1;
    uint32_t lead = 0, old = 0;
    void *p;
    int r = KW_EPERM;

    if (!ptr)
        return mod_alloc(8, size, self);
    if (!size) {
        kw_mod_free(ptr);
        return NULL;
    }
    if (size > 0x3FFFFFFFu)
        return NULL;
    lock();                         /* the size of a held block does not change */
    if (listed(b)) {
        lead = lead_of(b);
        r = b->link & BLK_HELD ? KW_EBUSY : kw_heap_resize(&kw_sys_heap, (uint8_t *)ptr - lead, lead + size, &old);
    }
    unlock();
    if (r == KW_EPERM)                     /* freed before, or not a block of a module */
        kw_fatal_hook(3, NULL);
    if (r != KW_ENOMEM)
        return r == KW_OK ? ptr : NULL;
    p = mod_alloc(8, size, self);
    if (p) {
        memcpy(p, ptr, old - lead);
        kw_mod_free(ptr);
    }
    return p;
}

KW_EXPORT(ipc, kw_mod_malloc);
KW_EXPORT(ipc, kw_mod_free);
KW_EXPORT(ipc, kw_mod_calloc);
KW_EXPORT(ipc, kw_mod_realloc);
KW_EXPORT(ipc, kw_mod_malloc_aligned);
#endif

/* ---- exports for loadable modules ------------------------------------------- */
/* No other function of this file and of kw_module_shell.c is exported: a thread of a program that loads, unloads or waits for
 * a module would be ended there when its own program is unloaded, and the other module would stay BUSY until the next reset. A
 * firmware that lets a program start others has a function of its own (group app) that hands the load to one of its threads. */
KW_EXPORT_HEADER(module, "kw/kw_module.h");
KW_EXPORT_RULE(module, "const " KW_EXPORT_CODES
               " KW_MOD_KILLED KW_MOD_STATE_LIVE KW_MOD_STATE_EXITED KW_MOD_STATE_STUCK KW_MOD_STATE_BUSY");
KW_EXPORT(module, kw_mod_list);
KW_EXPORT(module, kw_mod_ref);
KW_EXPORT(module, kw_mod_free_bytes);
KW_EXPORT_HEADER(module, "kw/app.h");
KW_EXPORT_AS(module, kw_app_exit, kw_mod_exit);

/* kw-rtos loadable modules: streaming loader, relocation, registry
 * (insmod / rmmod / lsmod) and application threads. See kw/kw_module.h. */
#include <string.h>
#include "kw/kw_module.h"

struct kw_mod {
    struct kw_mod *next;
    const kw_mod_info_t *info;      /* inside the loaded image */
    uint8_t *base;
    uint32_t size;
    uint32_t refs;
    int exit_code;
    void *arg;
    uint32_t *stack;                /* app only */
    kw_thread_t thread;             /* app only */
    uint8_t state;
};

static kw_heap_t mod_heap;
static kw_mutex_t mod_lock;
static struct kw_mod *mod_list;
static uint32_t kernel_build_id;

#define HDR_SIZE ((uint32_t)sizeof(kw_mod_header_t))
#define MAX_BSS  0x01000000u

int kw_mod_init(void *mem, uint32_t size, uint32_t build_id)
{
    kw_mutex_init(&mod_lock);
    mod_list = NULL;
    kernel_build_id = build_id;
    return kw_heap_init(&mod_heap, mem, size);
}

uint32_t kw_mod_free_bytes(void) { return mod_heap.free_bytes; }

/* ---- CRC-32 (same polynomial as zlib) ---------------------------------- */
static uint32_t crc_update(uint32_t crc, const uint8_t *p, uint32_t len)
{
    while (len--) {
        int k;
        crc ^= *p++;
        for (k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return crc;
}

/* ---- streaming loader -------------------------------------------------- */
void kw_mod_load_begin(kw_mod_loader_t *ld)
{
    memset(ld, 0, sizeof(*ld));
    ld->crc = 0xFFFFFFFFu;
}

static uint32_t reloc_bytes(const kw_mod_header_t *h)
{
    return (h->reloc_count * 2u + 3u) & ~3u;    /* table is padded to 4 */
}

static int header_check(kw_mod_loader_t *ld)
{
    kw_mod_header_t *h = &ld->hdr;
    kw_mod_header_t tmp = *h;

    if (h->magic != KW_MOD_MAGIC)
        return KW_ENOEXEC;
    if (h->build_id != kernel_build_id)
        return KW_EVERSION;
    if ((h->image_size & 3u) || h->image_size < sizeof(kw_mod_info_t) ||
        h->image_size > 0x40000u ||             /* 16-bit word index limit */
        h->bss_size > MAX_BSS || h->reloc_count > h->image_size / 4u ||
        (h->info_off & 3u) ||
        h->info_off > h->image_size - sizeof(kw_mod_info_t) ||
        h->total_size != HDR_SIZE + h->image_size + reloc_bytes(h))
        return KW_ENOEXEC;
    tmp.crc32 = 0;
    ld->crc = crc_update(0xFFFFFFFFu, (const uint8_t *)&tmp, HDR_SIZE);
    ld->base = (uint8_t *)kw_heap_alloc(&mod_heap, h->image_size + h->bss_size,
                                        KW_NO_WAIT);
    return ld->base ? KW_OK : KW_ENOMEM;
}

/* One relocation entry: add the load address to the 32-bit word at
 * image word index `idx`. */
static int reloc_apply(kw_mod_loader_t *ld, uint32_t idx)
{
    uint32_t off = idx * 4u, word;
    if (off > ld->hdr.image_size - 4u)
        return KW_ENOEXEC;
    memcpy(&word, ld->base + off, 4);
    word += (uint32_t)(uintptr_t)ld->base;
    memcpy(ld->base + off, &word, 4);
    return KW_OK;
}

int kw_mod_load_write(kw_mod_loader_t *ld, const void *data, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)data;

    if (ld->error)
        return ld->error;
    while (len) {
        uint32_t n;
        if (ld->got < HDR_SIZE) {
            n = HDR_SIZE - ld->got;
            if (n > len)
                n = len;
            memcpy((uint8_t *)&ld->hdr + ld->got, p, n);
            ld->got += n;
            if (ld->got == HDR_SIZE && (ld->error = header_check(ld)) != KW_OK)
                return ld->error;
        } else if (ld->got < HDR_SIZE + ld->hdr.image_size) {
            n = HDR_SIZE + ld->hdr.image_size - ld->got;
            if (n > len)
                n = len;
            memcpy(ld->base + (ld->got - HDR_SIZE), p, n);
            ld->crc = crc_update(ld->crc, p, n);
            ld->got += n;
        } else if (ld->got < ld->hdr.total_size) {
            uint32_t pos = ld->got - HDR_SIZE - ld->hdr.image_size;
            n = 1;
            ld->crc = crc_update(ld->crc, p, 1);
            if (pos < ld->hdr.reloc_count * 2u) {
                if (!(pos & 1u))
                    ld->half = *p;
                else if ((ld->error = reloc_apply(
                              ld, (uint32_t)ld->half | ((uint32_t)*p << 8))) != KW_OK)
                    return ld->error;
            }
            ld->got++;
        } else {
            return ld->error = KW_ENOEXEC;      /* longer than it claims */
        }
        p += n;
        len -= n;
    }
    return KW_OK;
}

/* ---- registry ---------------------------------------------------------- */
static struct kw_mod *find(const char *name)
{
    struct kw_mod *m;
    for (m = mod_list; m; m = m->next)
        if (strncmp(m->info->name, name, KW_MOD_NAME_LEN) == 0)
            return m;
    return NULL;
}

static void unlink_free(struct kw_mod *m)
{
    struct kw_mod **pp = &mod_list;
    while (*pp && *pp != m)
        pp = &(*pp)->next;
    if (*pp)
        *pp = m->next;
    kw_heap_free(&mod_heap, m->stack);
    kw_heap_free(&mod_heap, m->base);
    kw_heap_free(&mod_heap, m);
}

static void reap_locked(void)
{
    struct kw_mod *m = mod_list, *next;
    for (; m; m = next) {
        next = m->next;
        if (m->info->type == KW_MOD_APP && m->state == KW_MOD_STATE_EXITED &&
            !m->refs && kw_thread_join(&m->thread, KW_NO_WAIT) == KW_OK)
            unlink_free(m);
    }
}

void kw_mod_reap(void)
{
    kw_mutex_lock(&mod_lock, KW_FOREVER);
    reap_locked();
    kw_mutex_unlock(&mod_lock);
}

/* True if `fn` is a Thumb function address inside the module image. */
static int fn_ok(const kw_mod_loader_t *ld, uint32_t fn)
{
    uint32_t base = (uint32_t)(uintptr_t)ld->base;
    return (fn & 1u) && fn - 1u >= base && fn - 1u < base + ld->hdr.image_size;
}

#if UINTPTR_MAX == 0xFFFFFFFFu
static void app_entry(void *arg)
{
    struct kw_mod *m = (struct kw_mod *)arg;
    m->exit_code = m->info->main(m->arg);
    m->state = KW_MOD_STATE_EXITED;     /* freed later by the reaper */
}

/* Run the module. Called with mod_lock held and `m` already listed. */
static int start(struct kw_mod *m)
{
    const kw_mod_info_t *info = m->info;

    if (info->type == KW_MOD_DRIVER)
        return info->init();
    m->stack = (uint32_t *)kw_heap_alloc(&mod_heap, info->stack_size, KW_NO_WAIT);
    if (!m->stack)
        return KW_ENOMEM;
    return kw_thread_create(&m->thread, info->name, app_entry, m, m->stack,
                            info->stack_size, (uint8_t)info->prio,
                            KW_AFFINITY_ANY);
}
#else
/* Module code is 32-bit ARM: it cannot run on this host. */
static int start(struct kw_mod *m)
{
    (void)m;
    return KW_ENOEXEC;
}
#endif

int kw_mod_load_end(kw_mod_loader_t *ld, int commit, void *arg)
{
    const kw_mod_header_t *h = &ld->hdr;
    const kw_mod_info_t *info;
    struct kw_mod *m = NULL;
    int r = ld->error;

    if (r == KW_OK && !commit)
        r = KW_EINVAL;
    if (r == KW_OK && (ld->got < HDR_SIZE || ld->got != h->total_size ||
                       (ld->crc ^ 0xFFFFFFFFu) != h->crc32))
        r = KW_ENOEXEC;                 /* truncated or corrupt */
    if (r != KW_OK)
        goto fail;

    memset(ld->base + h->image_size, 0, h->bss_size);
    info = (const kw_mod_info_t *)(const void *)(ld->base + h->info_off);
    r = KW_ENOEXEC;
    if (!memchr(info->name, 0, KW_MOD_NAME_LEN) || !info->name[0])
        goto fail;
    if (info->type == KW_MOD_DRIVER) {
        if (!fn_ok(ld, (uint32_t)(uintptr_t)info->init) ||
            (info->exit && !fn_ok(ld, (uint32_t)(uintptr_t)info->exit)))
            goto fail;
    } else if (info->type == KW_MOD_APP) {
        if (!fn_ok(ld, (uint32_t)(uintptr_t)info->main) ||
            info->stack_size < 256u || info->stack_size > 0x100000u ||
            (info->stack_size & 7u) || info->prio >= KW_CFG_PRIO_LEVELS)
            goto fail;
    } else {
        goto fail;
    }

    kw_mutex_lock(&mod_lock, KW_FOREVER);
    reap_locked();
    if (find(info->name)) {
        r = KW_EEXIST;
    } else if (!(m = (struct kw_mod *)kw_heap_alloc(&mod_heap, sizeof(*m),
                                                    KW_NO_WAIT))) {
        r = KW_ENOMEM;
    } else {
        memset(m, 0, sizeof(*m));
        m->info = info;
        m->base = ld->base;
        m->size = h->image_size + h->bss_size;
        m->arg = arg;
        m->state = KW_MOD_STATE_LIVE;
        m->next = mod_list;
        mod_list = m;
        ld->base = NULL;                /* owned by the registry now */
        r = start(m);
        if (r != KW_OK)
            unlink_free(m);             /* init failed: nothing stays loaded */
    }
    kw_mutex_unlock(&mod_lock);
    if (r == KW_OK)
        return KW_OK;
fail:
    kw_heap_free(&mod_heap, ld->base);
    ld->base = NULL;
    ld->error = r;
    return r;
}

int kw_mod_load(const void *file, uint32_t size, void *arg)
{
    kw_mod_loader_t ld;
    kw_mod_load_begin(&ld);
    (void)kw_mod_load_write(&ld, file, size);
    return kw_mod_load_end(&ld, 1, arg);
}

int kw_mod_unload(const char *name)
{
    struct kw_mod *m;
    int r = KW_OK;

    kw_mutex_lock(&mod_lock, KW_FOREVER);
    reap_locked();
    m = find(name);
    if (!m) {
        r = KW_EINVAL;
    } else if (m->refs) {
        r = KW_EBUSY;
    } else if (m->info->type == KW_MOD_DRIVER) {
#if UINTPTR_MAX == 0xFFFFFFFFu
        if (!m->info->exit) {
            r = KW_EBUSY;               /* permanent module */
        } else {
            m->info->exit();
            unlink_free(m);
        }
#else
        r = KW_ENOEXEC;
#endif
    } else if (&m->thread == kw_thread_self()) {
        r = KW_EINVAL;                  /* an app ends by returning from main */
    } else {
        (void)kw_thread_abort(&m->thread);
        (void)kw_thread_join(&m->thread, KW_FOREVER);
        unlink_free(m);
    }
    kw_mutex_unlock(&mod_lock);
    return r;
}

static int ref_change(const char *name, int delta)
{
    struct kw_mod *m;
    int r = KW_OK;

    kw_mutex_lock(&mod_lock, KW_FOREVER);
    m = find(name);
    if (!m || (delta < 0 && !m->refs))
        r = KW_EINVAL;
    else
        m->refs += (uint32_t)delta;
    kw_mutex_unlock(&mod_lock);
    return r;
}

int kw_mod_get(const char *name) { return ref_change(name, 1); }
int kw_mod_put(const char *name) { return ref_change(name, -1); }

uint32_t kw_mod_list(kw_mod_status_t *buf, uint32_t max)
{
    struct kw_mod *m;
    uint32_t n = 0;

    kw_mutex_lock(&mod_lock, KW_FOREVER);
    for (m = mod_list; m && n < max; m = m->next, n++) {
        memcpy(buf[n].name, m->info->name, KW_MOD_NAME_LEN);
        buf[n].version = m->info->version;
        buf[n].type = (uint8_t)m->info->type;
        buf[n].state = m->state;
        buf[n].refs = m->refs;
        buf[n].base = m->base;
        buf[n].size = m->size;
        buf[n].exit_code = m->exit_code;
    }
    reap_locked();      /* exited apps were reported once; now release them */
    kw_mutex_unlock(&mod_lock);
    return n;
}

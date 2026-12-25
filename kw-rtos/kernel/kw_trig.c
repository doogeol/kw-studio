/* kw-rtos triggers (kw/kw_trig.h).
 *
 * Each trigger has one lock, which decides what belongs to a frame; no function of a list is called with it held. The list
 * of all triggers has a lock of its own, and the two are never held together. */
#include <string.h>
#include "kw_internal.h"
#include <kw/kw_trig.h>
#include <kw/kw_export.h>

/* Modules are compiled against these, and no option may change them. The host has pointers of another size. */
#define SIZE_IS(type, bytes) _Static_assert(sizeof(void *) != 4u || sizeof(type) == (bytes), "size of " #type)
SIZE_IS(kw_trig_ent_t, 16u);
SIZE_IS(kw_trig_ctx_t, 24u);
SIZE_IS(kw_trig_set_t, 8u);
SIZE_IS(kw_trig_job_t, 40u);
SIZE_IS(kw_trig_txn_t, 32u);
SIZE_IS(kw_trig_cfg_t, 24u);
SIZE_IS(kw_trig_stats_t, 24u);
SIZE_IS(kw_trig_t, 144u);

/* kw_trig_t.stage */
#define STAGE_ISR 0x01u

#if KW_CFG_TRIG_STATS
#define STAT(x) ((void)(x))
#else
#define STAT(x) ((void)0)
#endif

static kw_spinlock_t reg_lock;
static kw_trig_t *reg_first;

/* The link that points to t, or the empty one at the end. reg_lock held. */
static kw_trig_t **reg_find(const kw_trig_t *t)
{
    kw_trig_t **p = &reg_first;

    while (*p != NULL && *p != t)
        p = &(*p)->reg_next;
    return p;
}

int kw_trig_init(kw_trig_t *t, const kw_trig_cfg_t *cfg)
{
    int r = KW_EINVAL;
    uint32_t key;

    if (t == NULL || cfg == NULL || cfg->max_jobs == 0u)
        return KW_EINVAL;
    key = kw_spin_lock(&reg_lock);
    if (*reg_find(t) == NULL) {
        memset(t, 0, sizeof(*t));
        t->cfg = cfg;
        kw_evt_init(&t->evt);
        t->reg_next = reg_first;
        reg_first = t;
        r = KW_OK;
    }
    kw_spin_unlock(&reg_lock, key);
    return r;
}

int kw_trig_destroy(kw_trig_t *t)
{
    kw_trig_t **p;
    uint32_t key = kw_spin_lock(&reg_lock);
    int found = t != NULL && *reg_find(t) != NULL, busy;

    kw_spin_unlock(&reg_lock, key);
    if (!found)
        return KW_EINVAL;                   /* before anything looks into *t */
    key = kw_spin_lock(&t->lock);
    busy = t->n_jobs != 0u || t->done != t->seq;
    kw_spin_unlock(&t->lock, key);
    if (busy)
        return KW_EBUSY;
    key = kw_spin_lock(&reg_lock);
    p = reg_find(t);
    if (*p != NULL)
        *p = t->reg_next;
    kw_spin_unlock(&reg_lock, key);
    return KW_OK;
}

kw_trig_t *kw_trig_find(const char *name)
{
    kw_trig_t *t;
    uint32_t key;

    if (name == NULL)
        return NULL;
    /* The names are compared with the lock held: one may lie in a module that is being unloaded. */
    key = kw_spin_lock(&reg_lock);
    for (t = reg_first; t != NULL; t = t->reg_next)
        if (t->cfg->name != NULL && strcmp(t->cfg->name, name) == 0)
            break;
    kw_spin_unlock(&reg_lock, key);
    return t;
}

uint32_t kw_trig_frame(const kw_trig_t *t)
{
    return kw_arch_load(&t->seq);
}

uint32_t kw_trig_done(const kw_trig_t *t)
{
    uint32_t n = kw_arch_load(&t->done);

    kw_smp_mb();                            /* the caller may now reuse what the stages read */
    return n;
}

static void miss(const kw_trig_t *t, const kw_trig_ctx_t *c, int reason)
{
    if (t->cfg->on_miss != NULL)
        t->cfg->on_miss(c, reason);
}

/* One entry of the ISR stage, c->ent. No lock held. */
static void run_hard(const kw_trig_t *t, const kw_trig_ctx_t *c)
{
    const kw_trig_ent_t *e = c->ent;

    switch (e->mode) {
    case KW_TRIG_WORK:
#if KW_CFG_WORKQ
        if (t->cfg->wq != NULL && kw_work_submit(t->cfg->wq, (kw_work_t *)e->arg) != 0)
            break;
#endif
        miss(t, c, KW_TRIG_MISS_WORK);
        break;
    case KW_TRIG_NOTIFY:
        if (kw_thread_notify((kw_thread_t *)e->arg, e->bits) != KW_OK)
            miss(t, c, KW_TRIG_MISS_WAKE);
        break;
    case KW_TRIG_SEM:
        if (kw_sem_give((kw_sem_t *)e->arg) != KW_OK)
            miss(t, c, KW_TRIG_MISS_WAKE);
        break;
    default:
        e->fn(c, e->arg);
        break;
    }
}

void kw_trig_fire(kw_trig_t *t)
{
    kw_trig_ctx_t c = { .trig = t, .t0 = kw_arch_cycles_local() };
    const kw_trig_set_t *set;
    uint32_t i, key = kw_spin_lock(&t->lock);

    c.frame = t->seq;
    if ((t->stage & STAGE_ISR) != 0u) {
        STAT(t->stats.refire++);
        kw_spin_unlock(&t->lock, key);
        miss(t, &c, KW_TRIG_MISS_REFIRE);
        return;
    }
    /* The frame is closed here, in one hold of the lock: who had the lock before is in, who gets it later is late. */
    c.frame++;
    if (t->has_next != 0u && (int32_t)(c.frame - t->next_from) >= 0) {
        t->set = t->next_set;
        t->has_next = 0;
    }
    set = t->set;                           /* the whole frame runs with this one, whatever kw_trig_set_swap() does */
    t->stage |= STAGE_ISR;
    t->t0 = c.t0;
    kw_arch_store(&t->seq, c.frame);
    kw_spin_unlock(&t->lock, key);

    if (set != NULL)
        for (i = 0; i < set->n_hard; i++) {
            c.ent = &set->ent[i];
            run_hard(t, &c);
        }

    key = kw_spin_lock(&t->lock);
    t->stage &= (uint8_t)~STAGE_ISR;
    kw_smp_mb();                            /* kw_trig_done() takes no lock */
    kw_arch_store(&t->done, c.frame);
    kw_spin_unlock(&t->lock, key);
}

int kw_trig_set_swap(kw_trig_t *t, const kw_trig_set_t *set, uint32_t *from)
{
    uint32_t key = kw_spin_lock(&t->lock), next = t->seq + 1u;
    int busy = t->done != t->seq;

    if (busy) {
        t->next_set = set;
        t->next_from = next;
        t->has_next = 1;
    } else {                                /* no frame runs: nothing may point to the old list when this returns */
        t->set = set;
        t->has_next = 0;
    }
    kw_spin_unlock(&t->lock, key);
    if (from != NULL)
        *from = next;
    return busy;
}

KW_EXPORT_HEADER(trig, "kw/kw_trig.h");
KW_EXPORT_RULE(trig, "const " KW_EXPORT_CODES " KW_ELATE KW_CFG_TICK_HZ KW_NO_WAIT KW_FOREVER");
KW_EXPORT_RULE(trig, "const KW_TRIG_ISR KW_TRIG_SOFT KW_TRIG_WORK KW_TRIG_NOTIFY KW_TRIG_SEM KW_TRIG_F_FIRST KW_TRIG_F_RUN_LATE "
                     "KW_TRIG_REMOVED KW_TRIG_RUNNING KW_TRIG_IDLE KW_TRIG_MOD_NO_ISR KW_TRIG_MOD_NO_ATTACH");
KW_EXPORT_RULE(trig, "const KW_TRIG_MISS_DROP KW_TRIG_MISS_LATE KW_TRIG_MISS_OVERRUN KW_TRIG_MISS_SET KW_TRIG_MISS_DEADLINE "
                     "KW_TRIG_MISS_BUDGET KW_TRIG_MISS_WORK KW_TRIG_MISS_WAKE KW_TRIG_MISS_REFIRE");
/* A module that only finds a trigger hands the pointer on. One that sets up its own has memory for it: the key of
 * kw_trig_init() covers the layout. A list leads to its entries, whose functions get the context: kw_trig_set_swap(). */
KW_EXPORT_RULE(trig, "opaque kw_trig");
KW_EXPORT_RULE(trig, "nofollow kw_trig_ent kw_trig_job kw_workq");
KW_EXPORT_ATTR(trig, kw_trig_init, kw_trig_init, "uses=kw_trig,kw_trig_cfg");
KW_EXPORT(trig, kw_trig_destroy);
KW_EXPORT(trig, kw_trig_find);
KW_EXPORT(trig, kw_trig_fire);
KW_EXPORT(trig, kw_trig_frame);
KW_EXPORT(trig, kw_trig_done);
KW_EXPORT_ATTR(trig, kw_trig_set_swap, kw_trig_set_swap, "uses=kw_trig_ent,kw_trig_ctx");

/* Register file: the table-driven part of a behavioural model (kw_regfile.h).
 * 동작 모델에서 테이블에 따라 동작하는 레지스터 파일이다(kw_regfile.h). */
#include <stddef.h>
#include "kw_regfile.h"

static int find(const struct kw_regfile *f, uint32_t off)
{
    uint32_t i;

    for (i = 0; i < f->ndefs; i++)
        if (f->defs[i].off == off)
            return (int)i;
    return -1;
}

static void bad(const struct kw_regfile *f, const char *what, uint32_t a, uint32_t b)
{
    f->env->violation(f->env->host, what, a, b);
}

void kw_regfile_reset(struct kw_regfile *f)
{
    uint32_t i;

    for (i = 0; i < f->ndefs; i++)
        f->val[i] = f->defs[i].reset;
    f->nread = 0;
    f->nwrite = 0;
    f->mode = KW_REGFILE_LIVE;
}

void kw_regfile_init(struct kw_regfile *f, const struct kw_regdef *defs, uint32_t ndefs, uint32_t *val,
                     const struct kw_sim_env *env, void *owner)
{
    f->defs = defs;
    f->ndefs = ndefs;
    f->val = val;
    f->env = env;
    f->owner = owner;
    f->on_write = NULL;
    f->on_read = NULL;
    kw_regfile_reset(f);
}

uint32_t kw_regfile_read(struct kw_regfile *f, uint32_t off, uint32_t width)
{
    uint32_t ones = width >= 4u ? 0xFFFFFFFFu : (1u << (8u * width)) - 1u;
    const struct kw_regdef *d;
    uint32_t v;
    int i;

    if (f->mode == KW_REGFILE_DEAD)
        return ones;
    if ((i = find(f, off)) < 0) {
        bad(f, "register model: read of an offset without a register", off, width);
        return ones;
    }
    d = &f->defs[i];
    if (width != d->width) {
        bad(f, "register model: read with the wrong access width", off, width);
        return ones;
    }
    f->nread++;
    v = f->val[i] & ~d->wo;
    if (f->mode == KW_REGFILE_FROZEN)
        return v & ones;
    if (f->on_read != NULL)
        v = f->on_read(f, off, v);
    f->val[i] &= ~d->rc;
    return v & ones;
}

void kw_regfile_write(struct kw_regfile *f, uint32_t off, uint32_t width, uint32_t val)
{
    const struct kw_regdef *d;
    uint32_t writable, old;
    int i;

    if (f->mode != KW_REGFILE_LIVE)
        return;
    if ((i = find(f, off)) < 0) {
        bad(f, "register model: write to an offset without a register", off, val);
        return;
    }
    d = &f->defs[i];
    if (width != d->width) {
        bad(f, "register model: write with the wrong access width", off, width);
        return;
    }
    writable = d->rw | d->w1c | d->wo;
    if ((writable | d->ign) == 0u) {
        bad(f, "register model: write to a read-only register", off, val);
        return;
    }
    if ((val & ~(writable | d->ign)) != 0u)
        bad(f, "register model: 1 written to a read-only or reserved bit", off, val & ~(writable | d->ign));
    f->nwrite++;
    old = f->val[i];
    f->val[i] = ((old & ~d->rw) | (val & d->rw)) & ~(val & d->w1c);
    if (f->on_write != NULL)
        f->on_write(f, off, old, val);
}

uint32_t kw_regfile_get(const struct kw_regfile *f, uint32_t off)
{
    return f->val[find(f, off)];
}

void kw_regfile_set(struct kw_regfile *f, uint32_t off, uint32_t val)
{
    f->val[find(f, off)] = val;
}

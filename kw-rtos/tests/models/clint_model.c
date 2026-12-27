/* Behavioural model of a RISC-V CLINT: see clint_model.h.
 * RISC-V CLINT의 동작 모델이다. clint_model.h를 참고한다. */
#include <string.h>
#include "clint_model.h"

static uint64_t mtime(const struct clint_model *m)
{
    return m->base + (m->env->now_us(m->env->host) - m->t0) * m->hz / 1000000u;
}

static void update(struct clint_model *m)
{
    uint64_t t = mtime(m);
    uint32_t h;

    for (h = 0; h < m->harts; h++) {
        int on = t >= m->cmp[h];

        m->rises[h] += on && !(m->high >> h & 1u);
        m->high = (m->high & ~(1u << h)) | (uint32_t)on << h;
        m->env->irq_set(m->env->host, m->irq_timer + h, on);
        m->env->irq_set(m->env->host, m->irq_soft + h, (int)(m->soft >> h & 1u));
    }
}

/* The 64-bit register that holds the word at `off`, or NULL. `t`: where to put mtime.
 * off 위치의 워드가 들어 있는 64비트 레지스터 또는 NULL이다. t는 mtime을 저장할 곳이다. */
static uint64_t *wide(struct clint_model *m, uint32_t off, uint64_t *t)
{
    if (off >= CLINT_MODEL_MTIMECMP(0) && off < CLINT_MODEL_MTIMECMP(m->harts))
        return &m->cmp[(off - CLINT_MODEL_MTIMECMP(0)) / 8u];
    if ((off & ~7u) != CLINT_MODEL_MTIME)
        return NULL;
    *t = mtime(m);
    return t;
}

static int bad(struct clint_model *m, const char *what, uint32_t off, uint32_t width)
{
    m->env->violation(m->env->host, what, off, width);
    return 0;
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct clint_model *m = model;
    uint64_t t, *w = wide(m, off, &t);

    if (width != 4u || (w == NULL && off >= 4u * m->harts))
        return (uint32_t)bad(m, "clint: no 32-bit read of a register", off, width);
    return w != NULL ? (uint32_t)(*w >> (off & 4u ? 32u : 0u)) : m->soft >> (off / 4u) & 1u;
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t val)
{
    struct clint_model *m = model;
    uint64_t t, *w = wide(m, off, &t);
    uint32_t shift = off & 4u ? 32u : 0u;

    if (width != 4u || (w == NULL && off >= 4u * m->harts)) {
        (void)bad(m, "clint: no 32-bit write of a register", off, width);
        return;
    }
    if (w != NULL)
        *w = (*w & ~(0xFFFFFFFFull << shift)) | (uint64_t)val << shift;
    else
        m->soft = (m->soft & ~(1u << off / 4u)) | (val & 1u) << off / 4u;
    if (w == &t) {
        m->base = t;
        m->t0 = m->env->now_us(m->env->host);
    }
    update(m);
}

static void tick(void *model) { update(model); }

int clint_model_mtip(void *model, uint32_t hart)
{
    update(model);
    return (int)(((struct clint_model *)model)->high >> hart & 1u);
}

void clint_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct clint_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->harts = cfg->param[0] == 0u ? 1u : cfg->param[0] < CLINT_MODEL_HARTS ? cfg->param[0] : CLINT_MODEL_HARTS;
    m->hz = cfg->param[1] != 0u ? cfg->param[1] : 1000000u;
    m->irq_timer = cfg->irq[0];
    m->irq_soft = cfg->irq[1];
    m->t0 = env->now_us(env->host);
    update(m);
}

const struct kw_sim_model_ops clint_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc clint_model_desc = {
    "clint", sizeof(struct clint_model), &clint_model_ops, clint_model_init
};

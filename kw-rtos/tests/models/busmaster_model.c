/* See busmaster_model.h.
 * busmaster_model.h를 참고한다. */
#include <string.h>
#include "busmaster_model.h"

static const struct kw_regdef busmaster_defs[5] = {
    { .off = BM_SRC,    .width = 4, .rw = 0xFFFFFFFFu },
    { .off = BM_DST,    .width = 4, .rw = 0xFFFFFFFFu },
    { .off = BM_COUNT,  .width = 4, .rw = 0xFFFFFFFFu },
    { .off = BM_CTRL,   .width = 4, .rw = BM_CTRL_SRC_INC | BM_CTRL_DST_INC | BM_CTRL_USE_REQ | BM_CTRL_REQ, .wo = BM_CTRL_START },
    { .off = BM_STATUS, .width = 4, .w1c = BM_STATUS_DONE | BM_STATUS_ERR },
};

static void finish(struct busmaster_model *m, uint32_t bits)
{
    m->busy = 0;
    kw_regfile_set(&m->regs, BM_STATUS, kw_regfile_get(&m->regs, BM_STATUS) | bits);
}

static void update_irq(struct busmaster_model *m)
{
    m->env->irq_set(m->env->host, m->line, kw_regfile_get(&m->regs, BM_STATUS) != 0u);
}

static void on_write(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t val)
{
    struct busmaster_model *m = f->owner;

    (void)old;
    if (off == BM_CTRL && (val & BM_CTRL_START) != 0u)
        m->busy = 1;                    /* the transfer itself runs in tick() / 실제 전송은 tick()에서 진행된다. */
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    return kw_regfile_read(&((struct busmaster_model *)model)->regs, off, width);
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    kw_regfile_write(&((struct busmaster_model *)model)->regs, off, width, v);
    update_irq(model);
}

static void tick(void *model)
{
    struct busmaster_model *m = model;
    uint32_t ctrl = kw_regfile_get(&m->regs, BM_CTRL), src, dst, v;

    if (!m->busy)
        return;
    if (kw_regfile_get(&m->regs, BM_COUNT) == 0u) {
        finish(m, BM_STATUS_DONE);
    } else if (!(ctrl & BM_CTRL_USE_REQ) || m->env->req_get(m->env->host, (ctrl & BM_CTRL_REQ) >> 8)) {
        src = kw_regfile_get(&m->regs, BM_SRC);
        dst = kw_regfile_get(&m->regs, BM_DST);
        if (m->env->master_read(m->env->host, src, 4, &v) < 0 || m->env->master_write(m->env->host, dst, 4, v) < 0) {
            finish(m, BM_STATUS_ERR);
        } else {
            kw_regfile_set(&m->regs, BM_SRC, src + (ctrl & BM_CTRL_SRC_INC ? 4u : 0u));
            kw_regfile_set(&m->regs, BM_DST, dst + (ctrl & BM_CTRL_DST_INC ? 4u : 0u));
            kw_regfile_set(&m->regs, BM_COUNT, kw_regfile_get(&m->regs, BM_COUNT) - 1u);
        }
    }
    update_irq(m);
}

void busmaster_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct busmaster_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->line = cfg->irq[0];
    kw_regfile_init(&m->regs, busmaster_defs, 5, m->val, env, m);
    m->regs.on_write = on_write;
}

const struct kw_sim_model_ops busmaster_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc busmaster_model_desc = {
    "busmaster", sizeof(struct busmaster_model), &busmaster_model_ops, busmaster_model_init
};

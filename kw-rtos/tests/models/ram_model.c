/* See ram_model.h.
 * ram_model.h를 참고한다. */
#include <string.h>
#include "ram_model.h"

static int outside(struct ram_model *m, uint32_t off, uint32_t width)
{
    if (off + width <= RAM_MODEL_SIZE)
        return 0;
    m->env->violation(m->env->host, "ram: the region is larger than the model, offset", off, width);
    return 1;
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct ram_model *m = model;
    uint32_t i, v = 0;

    if (outside(m, off, width))
        return 0u;
    for (i = 0; i < width; i++)
        v |= (uint32_t)m->byte[off + i] << (8u * i);
    m->nread += width;
    return v;
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    struct ram_model *m = model;
    uint32_t i;

    if (outside(m, off, width))
        return;
    for (i = 0; i < width; i++)
        m->byte[off + i] = (uint8_t)(v >> (8u * i));
    m->nwritten += width;
}

void ram_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct ram_model *m = model;

    m->env = env;
    memset(m->byte, (int)(cfg->param[0] & 0xFFu), sizeof m->byte);
    m->nread = m->nwritten = 0u;
}

const struct kw_sim_model_ops ram_model_ops = { rd, wr, NULL };
const struct kw_sim_model_desc ram_model_desc = { "ram", sizeof(struct ram_model), &ram_model_ops, ram_model_init };

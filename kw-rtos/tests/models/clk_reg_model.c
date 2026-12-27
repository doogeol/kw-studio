/* Behavioural model of register-described clocks: see clk_reg_model.h. It depends only on kw_sim_model.h, so the simulated
 * register bus and, through ctypes, the instruction simulator host the same object.
 * 레지스터로 기술한 클록의 동작 모델이다. clk_reg_model.h를 참고한다. kw_sim_model.h에만 의존하므로 모의 레지스터 버스와
 * ctypes를 이용하는 명령어 시뮬레이터가 같은 객체를 쓴다. */
#include <string.h>
#include "clk_reg_model.h"

#define LIVE    0u
#define DEAD    1u
#define FROZEN  2u

/* The register takes accesses of its own width only.
 * 레지스터는 자체 폭과 같은 크기의 접근만 허용한다. */
static int bad(struct clk_reg_model *m, const char *what, uint32_t off, uint32_t width)
{
    if (width == 4u && (off & 3u) == 0u && off / 4u < CLK_REG_MODEL_REGS)
        return 0;
    m->env->violation(m->env->host, what, off, width);
    return 1;
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct clk_reg_model *m = model;

    if (bad(m, "clk_reg: no 32-bit read of a register", off, width))
        return 0;
    m->nread++;
    return m->mode == DEAD ? 0xFFFFFFFFu : m->reg[off / 4u];
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t val)
{
    struct clk_reg_model *m = model;

    if (bad(m, "clk_reg: no 32-bit write of a register", off, width) || m->mode != LIVE)
        return;
    if (m->nwrite < CLK_REG_MODEL_LOG)
        m->log[m->nwrite] = (struct clk_reg_write){ off, m->reg[off / 4u], val };
    m->nwrite++;
    m->reg[off / 4u] = val;
}

uint32_t clk_reg_model_get(const void *model, uint32_t off)
{
    return ((const struct clk_reg_model *)model)->reg[off / 4u % CLK_REG_MODEL_REGS];
}

void clk_reg_model_set(void *model, uint32_t off, uint32_t val)
{
    ((struct clk_reg_model *)model)->reg[off / 4u % CLK_REG_MODEL_REGS] = val;
}

int clk_reg_model_bit(const void *model, uint32_t off, uint32_t bit)
{
    return (int)(clk_reg_model_get(model, off) >> (bit & 31u) & 1u);
}

void clk_reg_model_clear(void *model)
{
    struct clk_reg_model *m = model;

    m->nread = m->nwrite = 0;
    memset(m->log, 0, sizeof m->log);
}

void clk_reg_model_kill(void *model) { ((struct clk_reg_model *)model)->mode = DEAD; }
void clk_reg_model_freeze(void *model) { ((struct clk_reg_model *)model)->mode = FROZEN; }

void clk_reg_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    (void)cfg;
    memset(model, 0, sizeof(struct clk_reg_model));
    ((struct clk_reg_model *)model)->env = env;
}

const struct kw_sim_model_ops clk_reg_model_ops = { rd, wr, NULL };
const struct kw_sim_model_desc clk_reg_model_desc = {
    "clk_reg", sizeof(struct clk_reg_model), &clk_reg_model_ops, clk_reg_model_init
};

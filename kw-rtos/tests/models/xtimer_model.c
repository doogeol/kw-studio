/* Behavioural model of the placeholder timer: see xtimer_model.h.
 * 가상 타이머의 동작 모델이다. xtimer_model.h를 참고한다. */
#include <string.h>
#include "xtimer_model.h"

enum { CTRL = 0x00, PRESCALE = 0x04, COUNT = 0x08, CMP = 0x0C, PERIOD = 0x10, STATUS = 0x14, FORCE = 0x18 };
#define EN          1u
#define IE          2u
#define PERIODIC    4u
#define MATCH       1u

static const struct kw_regdef defs[XTIMER_MODEL_REGS] = {
    { .off = CTRL, .width = 4, .rw = EN | IE | PERIODIC },
    { .off = PRESCALE, .width = 4, .rw = 0xFFFFu },
    { .off = COUNT, .width = 4 },
    { .off = CMP, .width = 4, .rw = 0xFFFFFFFFu },
    { .off = PERIOD, .width = 4, .rw = 0xFFFFFFFFu },
    { .off = STATUS, .width = 4, .w1c = MATCH },
    { .off = FORCE, .width = 4, .wo = 1u },
};

static int clocked(const struct xtimer_model *m)
{
    return m->clk == NULL || clk_reg_model_bit(m->clk, m->gate_off, m->gate_bit);
}

static void level(struct xtimer_model *m)
{
    int on = (kw_regfile_get(&m->f, CTRL) & IE) != 0u && (kw_regfile_get(&m->f, STATUS) & MATCH) != 0u;

    m->env->irq_set(m->env->host, m->irq, on && m->f.mode == KW_REGFILE_LIVE);     /* a dead unit drives no line
         * 꺼진 장치는 어떤 라인도 구동하지 않는다. */
}

static void match(struct xtimer_model *m)
{
    if (kw_regfile_get(&m->f, STATUS) & MATCH)
        return;
    m->matches++;
    kw_regfile_set(&m->f, STATUS, MATCH);
    if (kw_regfile_get(&m->f, CTRL) & PERIODIC)
        kw_regfile_set(&m->f, CMP, kw_regfile_get(&m->f, CMP) + kw_regfile_get(&m->f, PERIOD));
}

/* The counter from now on counts from `c`.
 * 지금부터 카운터는 c부터 센다. */
static void rebase(struct xtimer_model *m, uint64_t c)
{
    m->t0 = m->env->now_us(m->env->host);
    m->c0 = c;
}

/* Brings counter and match up to the present time.
 * 현재 시각까지 카운터와 일치 상태를 갱신한다. */
static uint64_t update(struct xtimer_model *m)
{
    uint64_t c = m->seen, us = m->env->now_us(m->env->host) - m->t0;

    if ((kw_regfile_get(&m->f, CTRL) & EN) != 0u && clocked(m))
        c = m->c0 + us * m->hz / (1000000ull * (kw_regfile_get(&m->f, PRESCALE) + 1u));
    else
        rebase(m, c);
    if (c > m->seen) {
        /* Counts from the last look to the next equality: 1 to 2^32.
         * 마지막 확인부터 다음 일치까지 걸리는 카운트 수다. 1~2^32 범위다. */
        uint64_t to = (uint64_t)(uint32_t)(kw_regfile_get(&m->f, CMP) - (uint32_t)m->seen - 1u) + 1u;

        if (c - m->seen >= to)
            match(m);
        m->seen = c;
    }
    level(m);
    return c;
}

static uint32_t on_read(struct kw_regfile *f, uint32_t off, uint32_t val)
{
    struct xtimer_model *m = f->owner;

    return off == COUNT ? (uint32_t)m->seen : val;
}

static void on_write(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t val)
{
    struct xtimer_model *m = f->owner;

    if ((off == CTRL && ((old ^ val) & EN)) || (off == PRESCALE && old != val))
        rebase(m, m->seen);
    if (off == FORCE && (val & 1u)) {
        m->forced += (kw_regfile_get(f, STATUS) & MATCH) == 0u;
        match(m);
    }
}

static int no_clock(struct xtimer_model *m, uint32_t off)
{
    if (clocked(m) || m->f.mode != KW_REGFILE_LIVE)
        return 0;
    m->env->violation(m->env->host, "xtimer: access while the clock is off", off, 0);
    return 1;
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct xtimer_model *m = model;

    (void)update(m);
    return no_clock(m, off) ? 0xFFFFFFFFu : kw_regfile_read(&m->f, off, width);
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t val)
{
    struct xtimer_model *m = model;

    (void)update(m);
    if (no_clock(m, off))
        return;
    kw_regfile_write(&m->f, off, width, val);
    level(m);
}

static void tick(void *model) { (void)update(model); }

uint32_t xtimer_model_count(void *model) { return (uint32_t)update(model); }

void xtimer_model_set_count(void *model, uint32_t count)
{
    struct xtimer_model *m = model;

    (void)update(m);
    rebase(m, count);
    m->seen = count;
}

void xtimer_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct xtimer_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->irq = cfg->irq[0];
    m->hz = cfg->param[1] != 0u ? cfg->param[1] : 1000000u;
    m->clk = cfg->link[0];
    m->gate_off = cfg->param[2];
    m->gate_bit = cfg->param[3];
    kw_regfile_init(&m->f, defs, XTIMER_MODEL_REGS, m->val, env, m);
    m->f.on_read = on_read;
    m->f.on_write = on_write;
    rebase(m, cfg->param[0]);
    m->seen = cfg->param[0];
}

const struct kw_sim_model_ops xtimer_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc xtimer_model_desc = {
    "xtimer", sizeof(struct xtimer_model), &xtimer_model_ops, xtimer_model_init
};

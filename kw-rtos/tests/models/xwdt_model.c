/* Behavioural model of the placeholder watchdog: see xwdt_model.h.
 * 가상 watchdog의 동작 모델이다. xwdt_model.h를 참고한다. */
#include <string.h>
#include "xwdt_model.h"

enum { CTRL = 0x00, LOAD = 0x04, FEED = 0x08, COUNT = 0x0C, CAUSE = 0x10, KEY = 0x14 };
#define EN          1u
#define UNIT_US     8000ull

static const struct kw_regdef defs[XWDT_MODEL_REGS] = {
    { .off = CTRL, .width = 4, .rw = EN },
    { .off = LOAD, .width = 4, .rw = 0xFFFu, .reset = 0xFFFu },
    { .off = FEED, .width = 4, .wo = 0xFFFFFFFFu },
    { .off = COUNT, .width = 4 },
    { .off = CAUSE, .width = 4, .w1c = 1u },
    { .off = KEY, .width = 4, .wo = 0xFFFFFFFFu },
};

static uint64_t now(const struct xwdt_model *m) { return m->env->now_us(m->env->host); }

static void violation(struct xwdt_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

/* The count starts again.
 * 카운트를 다시 시작한다. */
static void restart(struct xwdt_model *m) { m->end = now(m) + kw_regfile_get(&m->f, LOAD) * UNIT_US; }

static void update(struct xwdt_model *m)
{
    if ((kw_regfile_get(&m->f, CTRL) & EN) != 0u && now(m) >= m->end) {
        m->expired++;
        kw_regfile_set(&m->f, CTRL, 0u);
        kw_regfile_set(&m->f, CAUSE, 1u);
    }
}

uint32_t xwdt_model_left(void *model)
{
    struct xwdt_model *m = model;

    update(m);
    return (kw_regfile_get(&m->f, CTRL) & EN) != 0u ? (uint32_t)((m->end - now(m) + 999u) / 1000u) : 0u;
}

static uint32_t on_read(struct kw_regfile *f, uint32_t off, uint32_t val)
{
    return off == COUNT ? xwdt_model_left(f->owner) : val;
}

static void on_write(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t val)
{
    struct xwdt_model *m = f->owner;

    if (off == LOAD && kw_regfile_get(f, LOAD) == 0u)
        violation(m, "xwdt: LOAD must be 1 to 4095", off, val);
    if (off == CTRL && (val & EN) != 0u && (old & EN) == 0u)
        restart(m);
    if (off == CTRL && (val & EN) == 0u && (old & EN) != 0u && !(m->key && m->stoppable)) {
        kw_regfile_set(f, CTRL, old);
        m->refused++;
        violation(m, "xwdt: stopped without KEY, or it cannot be stopped", m->key, m->stoppable);
    }
    if (off == FEED) {
        if (val == 0xA5u) {
            m->feeds++;
            restart(m);
        } else {
            violation(m, "xwdt: wrong value written to FEED", off, val);
        }
    }
    m->key = off == KEY && val == 0x57D7u;
    if (off == KEY && !m->key)
        violation(m, "xwdt: wrong value written to KEY", off, val);
}

static int no_clock(struct xwdt_model *m, uint32_t off)
{
    if (m->clk == NULL || clk_reg_model_bit(m->clk, m->gate_off, m->gate_bit) || m->f.mode != KW_REGFILE_LIVE)
        return 0;
    violation(m, "xwdt: access while the clock is off", off, 0);
    return 1;
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct xwdt_model *m = model;

    update(m);
    if (no_clock(m, off))
        return 0xFFFFFFFFu;
    m->key = 0;
    return kw_regfile_read(&m->f, off, width);
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t val)
{
    struct xwdt_model *m = model;

    update(m);
    if (!no_clock(m, off))
        kw_regfile_write(&m->f, off, width, val);
}

static void tick(void *model) { update(model); }

void xwdt_model_reboot(void *model)
{
    struct xwdt_model *m = model;
    uint32_t cause = kw_regfile_get(&m->f, CAUSE);

    kw_regfile_reset(&m->f);
    kw_regfile_set(&m->f, CAUSE, cause);
    m->key = 0;
}

void xwdt_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct xwdt_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->stoppable = cfg->param[0];
    m->clk = cfg->link[0];
    m->gate_off = cfg->param[2];
    m->gate_bit = cfg->param[3];
    kw_regfile_init(&m->f, defs, XWDT_MODEL_REGS, m->val, env, m);
    m->f.on_read = on_read;
    m->f.on_write = on_write;
    if (cfg->param[1] != 0u) {
        kw_regfile_set(&m->f, LOAD, (cfg->param[1] + 7u) / 8u);
        kw_regfile_set(&m->f, CTRL, EN);
        restart(m);
    }
}

const struct kw_sim_model_ops xwdt_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc xwdt_model_desc = { "xwdt", sizeof(struct xwdt_model), &xwdt_model_ops, xwdt_model_init };

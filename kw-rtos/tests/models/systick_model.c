/* Behavioural model of SysTick: see systick_model.h.
 * SysTick의 동작 모델이다. systick_model.h를 참고한다. */
#include <string.h>
#include "systick_model.h"

enum { CSR = 0x0, RVR = 0x4, CVR = 0x8, CALIB = 0xC };
#define ENABLE      (1u << 0)
#define TICKINT     (1u << 1)
#define CLKSOURCE   (1u << 2)
#define COUNTFLAG   (1u << 16)
#define NOREF       (1u << 31)

static const struct kw_regdef defs[SYSTICK_MODEL_REGS] = {
    { .off = CSR, .width = 4, .rw = ENABLE | TICKINT | CLKSOURCE, .rc = COUNTFLAG, .ign = COUNTFLAG },
    { .off = RVR, .width = 4, .rw = 0xFFFFFFu },
    { .off = CVR, .width = 4, .reset = 0x5A5A5Au, .ign = 0xFFFFFFFFu },
    { .off = CALIB, .width = 4 },
};

/* Clocks of the selected source since time 0.
 * 시각 0부터 선택한 소스의 클록 수 */
static uint64_t clocks(const struct systick_model *m)
{
    uint32_t hz = (kw_regfile_get(&m->f, CSR) & CLKSOURCE) != 0u ? m->cpu_hz : m->ref_hz;

    return m->env->now_us(m->env->host) * hz / 1000000u;
}

static void update(struct systick_model *m)
{
    uint32_t csr = kw_regfile_get(&m->f, CSR), rvr = kw_regfile_get(&m->f, RVR), v = kw_regfile_get(&m->f, CVR);
    uint64_t t = clocks(m), n = t - m->t;

    m->t = t;
    if ((csr & ENABLE) == 0u || n == 0u)
        return;
    if (v == 0u) {                      /* the clock behind a 0 loads RVR; a 0 there keeps the counter at 0
                                         * 0이 된 다음 클록에 RVR 값을 로드한다. RVR이 0이면 카운터는 계속 0이다. */
        if (rvr == 0u)
            return;
        v = rvr;
        n--;
    }
    if (n < v) {
        kw_regfile_set(&m->f, CVR, v - (uint32_t)n);
        return;
    }
    n = (n - v) % ((uint64_t)rvr + 1u);                         /* 1 -> 0 at least once; n clocks since the last time
                                                                 * 1에서 0으로 적어도 한 번 바뀌었다. 마지막 전환 이후 n클록이
                                                                 * 지났다. */
    kw_regfile_set(&m->f, CVR, n == 0u ? 0u : rvr + 1u - (uint32_t)n);
    kw_regfile_set(&m->f, CSR, csr | COUNTFLAG);
    if ((csr & TICKINT) != 0u) {
        m->pends++;
        m->env->irq_set(m->env->host, m->irq, 1);
    }
}

static void on_write(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t val)
{
    struct systick_model *m = f->owner;

    (void)old; (void)val;
    if (off == CVR) {                   /* any value clears the counter and the flag, without an exception
                                         * 어떤 값을 써도 예외를 발생시키지 않고 카운터와 플래그를 지운다. */
        kw_regfile_set(f, CVR, 0u);
        kw_regfile_set(f, CSR, kw_regfile_get(f, CSR) & ~COUNTFLAG);
    }
    if (off == CSR) {
        if (m->ref_hz == 0u)
            kw_regfile_set(f, CSR, kw_regfile_get(f, CSR) | CLKSOURCE);
        m->t = clocks(m);               /* perhaps another source / 소스가 바뀌었을 수도 있다. */
    }
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct systick_model *m = model;

    update(m);
    return kw_regfile_read(&m->f, off, width);
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t val)
{
    struct systick_model *m = model;

    update(m);
    kw_regfile_write(&m->f, off, width, val);
}

static void tick(void *model) { update(model); }

void systick_model_taken(void *model)
{
    struct systick_model *m = model;

    m->env->irq_set(m->env->host, m->irq, 0);
}

void systick_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct systick_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->irq = cfg->irq[0];
    m->cpu_hz = cfg->param[0] != 0u ? cfg->param[0] : 1000000u;
    m->ref_hz = cfg->param[1];
    kw_regfile_init(&m->f, defs, SYSTICK_MODEL_REGS, m->val, env, m);
    m->f.on_write = on_write;
    kw_regfile_set(&m->f, CSR, m->ref_hz == 0u ? CLKSOURCE : 0u);
    kw_regfile_set(&m->f, CALIB, (cfg->param[2] & 0xFFFFFFu) | (m->ref_hz == 0u ? NOREF : 0u));
    m->t = clocks(m);
}

const struct kw_sim_model_ops systick_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc systick_model_desc = {
    "systick", sizeof(struct systick_model), &systick_model_ops, systick_model_init
};

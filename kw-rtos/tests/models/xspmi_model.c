/* Behavioural model of the invented SPMI controller, see xspmi_model.h. The registers are those of the table in its
 * specification, written down here a second time: a wrong number in the header of the driver is found.
 * 가상 SPMI 컨트롤러의 동작 모델이다. xspmi_model.h를 참고한다. 드라이버 헤더에서 잘못 적은 번호를 찾도록 명세의 표에 있는
 * 레지스터를 여기에도 직접 적었다. */
#include <string.h>
#include <kw/reg.h>
#include "xspmi_model.h"

#define CTRL    0x00u
#define CTRL_EN     KW_BIT(0)
#define CTRL_IE     KW_BIT(1)
#define CMD     0x04u
#define CMD_ABORT   KW_BIT(16)
#define ADDR    0x08u
#define WDATA0  0x0Cu
#define RDATA0  0x1Cu
#define STATUS  0x2Cu
#define S_DONE      KW_BIT(0)
#define S_BUSY      KW_BIT(1)
#define S_ACKBIT    KW_BIT(2)
#define S_RDERR     KW_BIT(3)

static const struct kw_regdef xspmi_defs[12] = {
    { .off = CTRL,         .width = 4, .rw = CTRL_EN | CTRL_IE },
    { .off = CMD,          .width = 4, .wo = 0x1FFFu | CMD_ABORT },
    { .off = ADDR,         .width = 4, .rw = 0xFFFFu },
    { .off = WDATA0,       .width = 4, .rw = 0xFFFFFFFFu },
    { .off = WDATA0 + 4u,  .width = 4, .rw = 0xFFFFFFFFu },
    { .off = WDATA0 + 8u,  .width = 4, .rw = 0xFFFFFFFFu },
    { .off = WDATA0 + 12u, .width = 4, .rw = 0xFFFFFFFFu },
    { .off = RDATA0,       .width = 4 },
    { .off = RDATA0 + 4u,  .width = 4 },
    { .off = RDATA0 + 8u,  .width = 4 },
    { .off = RDATA0 + 12u, .width = 4 },
    { .off = STATUS,       .width = 4, .w1c = S_DONE },
};

static uint32_t get(const struct xspmi_model *m, uint32_t off) { return kw_regfile_get(&m->regs, off); }
static uint64_t now_ns(const struct xspmi_model *m) { return m->env->now_us(m->env->host) * 1000u; }
static void bad(struct xspmi_model *m, const char *what, uint32_t a) { m->env->violation(m->env->host, what, a, m->busy); }

static void update_irq(struct xspmi_model *m)
{
    m->env->irq_set(m->env->host, m->line, (get(m, CTRL) & CTRL_EN) != 0u && (get(m, CTRL) & CTRL_IE) != 0u &&
                    (get(m, STATUS) & S_DONE) != 0u);
}

static void complete(struct xspmi_model *m)
{
    struct spmi_answer a;
    uint32_t i;

    if (!m->busy || m->stall || m->regs.mode != KW_REGFILE_LIVE || now_ns(m) < m->done_ns)
        return;
    m->busy = 0;
    spmi_bus_model_run(m->bus, &m->seq, &a);
    m->ack = a.ack;
    m->rderr = a.read_error;
    for (i = 0; i < 16u; i += 4u)
        kw_regfile_set(&m->regs, RDATA0 + i, a.in[i] | (uint32_t)a.in[i + 1u] << 8 | (uint32_t)a.in[i + 2u] << 16 |
                       (uint32_t)a.in[i + 3u] << 24);
    kw_regfile_set(&m->regs, STATUS, S_DONE);
    update_irq(m);
}

static void command(struct xspmi_model *m, uint32_t v)
{
    uint32_t i;

    if (v & CMD_ABORT) {
        if (v != CMD_ABORT)
            bad(m, "xspmi: ABORT is written alone", v);
        m->busy = 0;
        m->aborts++;
        return;
    }
    if (m->busy) {
        bad(m, "xspmi: CMD while a sequence is running", v);
        return;
    }
    if (!(get(m, CTRL) & CTRL_EN)) {
        bad(m, "xspmi: CMD while the IP is off", v);
        return;
    }
    if (get(m, STATUS) & S_DONE)
        bad(m, "xspmi: CMD before the end of the last sequence was taken", v);
    m->ack = m->rderr = 0;
    m->seq = (struct spmi_seq){ .id = (v >> 8) & 15u, .group = (v >> 12) & 1u, .cmd = (uint8_t)v, .addr = (uint16_t)get(m, ADDR) };
    for (i = 0; i < 16u; i++)
        m->seq.out[i] = (uint8_t)(get(m, WDATA0 + (i & ~3u)) >> (8u * (i & 3u)));
    m->busy = 1;
    m->done_ns = now_ns(m) + (uint64_t)m->frame_ns * spmi_bus_model_frames((uint8_t)v);
}

static void on_write(struct kw_regfile *f, uint32_t at, uint32_t old, uint32_t v)
{
    struct xspmi_model *m = f->owner;

    (void)old;
    if (at == CMD) {
        command(m, v);
    } else if (at == CTRL && !(v & CTRL_EN)) {
        if (m->busy)
            bad(m, "xspmi: switched off while a sequence is running", v);
        m->busy = 0;
    } else if (m->busy && at != STATUS && at != CTRL) {
        bad(m, "xspmi: register written while a sequence is running", at);
    }
}

static uint32_t on_read(struct kw_regfile *f, uint32_t at, uint32_t val)
{
    struct xspmi_model *m = f->owner;

    if (at == STATUS)
        return val | (m->busy ? S_BUSY : 0u) | (m->ack ? S_ACKBIT : 0u) | (m->rderr ? S_RDERR : 0u);
    if (at >= RDATA0 && at < STATUS && m->busy)
        bad(m, "xspmi: RDATA read while a sequence is running", at);
    return val;
}

static uint32_t rd(void *model, uint32_t at, uint32_t width)
{
    struct xspmi_model *m = model;

    complete(m);
    return kw_regfile_read(&m->regs, at, width);
}

static void wr(void *model, uint32_t at, uint32_t width, uint32_t v)
{
    struct xspmi_model *m = model;

    complete(m);
    kw_regfile_write(&m->regs, at, width, v);
    if (m->regs.mode == KW_REGFILE_LIVE)
        update_irq(m);
}

static void tick(void *model) { complete(model); }

void xspmi_model_kill(void *model)
{
    struct xspmi_model *m = model;

    m->regs.mode = KW_REGFILE_DEAD;
    m->env->irq_set(m->env->host, m->line, 0);
}

void xspmi_model_freeze(void *model) { ((struct xspmi_model *)model)->regs.mode = KW_REGFILE_FROZEN; }

void xspmi_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct xspmi_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->line = cfg->irq[0];
    m->frame_ns = cfg->param[0] != 0u ? cfg->param[0] : 1000u;
    m->bus = cfg->link[0];
    kw_regfile_init(&m->regs, xspmi_defs, 12, m->val, env, m);
    m->regs.on_read = on_read;
    m->regs.on_write = on_write;
}

const struct kw_sim_model_ops xspmi_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc xspmi_model_desc = { "xspmi", sizeof(struct xspmi_model), &xspmi_model_ops, xspmi_model_init };

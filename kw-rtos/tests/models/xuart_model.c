/* Behavioural model of the invented UART. It depends only on kw_sim_model.h and the register file; the register numbers
 * are written down here a second time, from the table of the design, so that a slip in the driver's header shows.
 * 가상 UART의 동작 모델이다. kw_sim_model.h와 레지스터 파일에만 의존한다. 드라이버 헤더의 실수를 찾을 수 있도록 설계 표의
 * 레지스터 번호를 여기에도 직접 적었다. */
#include <string.h>
#include "xuart_model.h"

#define DATA    0x00u
#define STATUS  0x04u
#define   ST_RXNE   0x1u
#define   ST_TXNF   0x2u
#define   ST_TXIDLE 0x4u
#define CTRL    0x08u
#define   EN        0x001u
#define   RXIE      0x002u
#define   TXIE      0x004u
#define   PAREN     0x008u
#define   PARODD    0x010u
#define   STOP2     0x020u
#define   FLOW      0x040u
#define   BITS(c)   ((((c) >> 8) & 3u) + 5u)
#define BAUDDIV 0x0Cu
#define FLAG_OE 0x800u

static const struct kw_regdef xuart_defs[4] = {
    { .off = DATA,    .width = 4, .wo = 0xFFu },        /* on_write pushes, on_read pops
                                                         * on_write에서 넣고 on_read에서 꺼낸다. */
    { .off = STATUS,  .width = 4 },                     /* on_read makes it / on_read에서 만든다. */
    { .off = CTRL,    .width = 4, .rw = EN | RXIE | TXIE | PAREN | PARODD | STOP2 | FLOW | 0x300u },
    { .off = BAUDDIV, .width = 4, .rw = 0xFFFFFu },
};

static void bad(struct xuart_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

static uint32_t ctrl_of(const struct xuart_model *m) { return kw_regfile_get(&m->regs, CTRL); }

static uint64_t frame_ns(const struct xuart_model *m)
{
    uint32_t c = ctrl_of(m);
    uint64_t bits = 1u + BITS(c) + ((c & PAREN) != 0u) + ((c & STOP2) != 0u ? 2u : 1u);

    return bits * kw_regfile_get(&m->regs, BAUDDIV) * 1000000000u / m->clock_hz;
}

static uint32_t status(const struct xuart_model *m)
{
    return (m->rx_count != 0u ? ST_RXNE : 0u) | (m->tx_count < m->depth ? ST_TXNF : 0u) |
           (m->tx_count == 0u && !m->shifting ? ST_TXIDLE : 0u);
}

static void update_irq(struct xuart_model *m)
{
    uint32_t c = ctrl_of(m), st = status(m);

    m->env->irq_set(m->env->host, m->line,
                    (c & EN) != 0u && (((c & RXIE) != 0u && (st & ST_RXNE) != 0u) || ((c & TXIE) != 0u && (st & ST_TXNF) != 0u)));
}

/* The shift register up to the present time: a large step may send many bytes.
 * 현재 시각까지 시프트 레지스터를 진행한다. 시간이 크게 뛰면 여러 바이트를 보낼 수도 있다. */
static void advance(struct xuart_model *m)
{
    uint64_t now = m->env->now_us(m->env->host) * 1000u, start = now;

    for (;;) {
        if (m->shifting) {
            if (m->frozen || now < m->shift_end)
                return;
            m->shifting = 0;
            start = m->shift_end;
            if (m->out_count == XUART_MODEL_OUT)
                m->out_lost++;
            else
                m->out[(m->out_head + m->out_count++) % XUART_MODEL_OUT] = m->shift;
        }
        if (m->tx_count == 0u || !m->started || (m->hold && (ctrl_of(m) & FLOW) != 0u))
            return;
        m->shift = m->tx[m->tx_head];
        m->tx_head = (m->tx_head + 1u) % XUART_MODEL_FIFO;
        m->tx_count--;
        m->shifting = 1;
        m->shift_end = start + frame_ns(m);
    }
}

static uint32_t on_read(struct kw_regfile *f, uint32_t off, uint32_t val)
{
    struct xuart_model *m = f->owner;

    if (off == STATUS)
        return status(m);
    if (off != DATA)
        return val;
    m->nread++;
    if (m->rx_count == 0u) {
        bad(m, "xuart: DATA read while the receive FIFO is empty", off, 0);
        return 0;
    }
    val = m->rx[m->rx_head];
    m->rx_head = (m->rx_head + 1u) % XUART_MODEL_FIFO;
    m->rx_count--;
    return val;
}

static void on_write(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t v)
{
    struct xuart_model *m = f->owner;

    if (off == DATA) {
        m->nwrite++;
        if ((ctrl_of(m) & EN) == 0u)
            bad(m, "xuart: DATA written while EN is 0", off, v);
        else if (m->tx_count == m->depth)
            bad(m, "xuart: DATA written while the transmit FIFO is full", off, v);
        else
            m->tx[(m->tx_head + m->tx_count++) % XUART_MODEL_FIFO] = (uint8_t)v;
    } else if (off == CTRL) {
        if ((v & EN) == 0u) {
            m->aborted += m->tx_count + m->shifting;
            m->rx_count = m->tx_count = 0;
            m->shifting = m->started = m->lost = 0;
        } else if ((old & EN) == 0u) {
            m->started = !m->erratum;
            if (kw_regfile_get(f, BAUDDIV) == 0u)
                bad(m, "xuart: EN set without a divider", off, v);
        }
    } else if (off == BAUDDIV) {
        if (v == 0u)
            bad(m, "xuart: divider 0", off, v);
        if ((ctrl_of(m) & EN) != 0u)
            m->started = 1;
    }
}

static int clocked(struct xuart_model *m, uint32_t off)
{
    if (m->gate == NULL || (m->gate[m->gate_bit / 32u] >> (m->gate_bit % 32u) & 1u) != 0u)
        return 1;
    bad(m, "xuart: register access while the clock is off", off, m->gate_bit);
    return 0;
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct xuart_model *m = model;
    uint32_t v;

    if (!clocked(m, off))
        return 0;
    advance(m);
    v = kw_regfile_read(&m->regs, off, width);
    update_irq(m);
    return v;
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    struct xuart_model *m = model;

    if (!clocked(m, off))
        return;
    advance(m);
    kw_regfile_write(&m->regs, off, width, v);
    advance(m);
    update_irq(m);
}

static void tick(void *model)
{
    advance(model);
    update_irq(model);
}

static uint32_t receive(struct xuart_model *m, uint32_t word)
{
    if ((ctrl_of(m) & EN) == 0u)
        return 0;                       /* nobody listens / 받는 쪽이 없다. */
    if (m->rx_count == m->depth) {
        m->lost = 1;
        return 0;
    }
    if (m->lost)
        word |= FLAG_OE;
    m->lost = 0;
    m->rx[(m->rx_head + m->rx_count++) % XUART_MODEL_FIFO] = (uint16_t)word;
    return 1;
}

uint32_t xuart_model_feed(void *model, const uint8_t *bytes, uint32_t n)
{
    uint32_t i, fitted = 0;

    for (i = 0; i < n; i++)
        fitted += receive(model, bytes[i]);
    update_irq(model);
    return fitted;
}

uint32_t xuart_model_feed_err(void *model, uint8_t byte, uint32_t flags)
{
    uint32_t r = receive(model, byte | (flags & 7u) << 8);

    update_irq(model);
    return r;
}

uint32_t xuart_model_room(const void *model)
{
    const struct xuart_model *m = model;

    return m->depth - m->rx_count;
}

uint32_t xuart_model_take(void *model, uint8_t *buf, uint32_t max)
{
    struct xuart_model *m = model;
    uint32_t n;

    for (n = 0; n < max && m->out_count != 0u; n++) {
        buf[n] = m->out[m->out_head];
        m->out_head = (m->out_head + 1u) % XUART_MODEL_OUT;
        m->out_count--;
    }
    return n;
}

uint32_t xuart_model_baud(const void *model)
{
    const struct xuart_model *m = model;
    uint32_t div = kw_regfile_get(&m->regs, BAUDDIV);

    return div == 0u ? 0u : m->clock_hz / div;
}

void xuart_model_hold(void *model, int on)
{
    ((struct xuart_model *)model)->hold = on != 0;
    tick(model);
}

/* What was on its way takes its whole time again.
 * 전송 중이던 바이트도 처음부터 걸리는 시간이 다시 필요하다. */
void xuart_model_freeze(void *model, int on)
{
    struct xuart_model *m = model;

    m->frozen = on != 0;
    if (!on && m->shifting)
        m->shift_end = m->env->now_us(m->env->host) * 1000u + frame_ns(m);
    tick(model);
}

uint32_t xuart_model_reg(const void *model, uint32_t off)
{
    return kw_regfile_get(&((const struct xuart_model *)model)->regs, off);
}

void xuart_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct xuart_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->line = cfg->irq[0];
    m->depth = cfg->param[0] != 0u && cfg->param[0] <= XUART_MODEL_FIFO ? cfg->param[0] : 16u;
    m->erratum = cfg->param[1] != 0u;
    m->gate = cfg->link[0];
    m->gate_bit = cfg->param[2];
    m->clock_hz = cfg->param[3] != 0u ? cfg->param[3] : 8000000u;
    kw_regfile_init(&m->regs, xuart_defs, 4, m->val, env, m);
    m->regs.on_read = on_read;
    m->regs.on_write = on_write;
}

const struct kw_sim_model_ops xuart_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc xuart_model_desc = {
    "xuart", sizeof(struct xuart_model), &xuart_model_ops, xuart_model_init
};

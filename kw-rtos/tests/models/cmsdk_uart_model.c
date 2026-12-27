/* Behavioural model of the CMSDK APB UART. It depends only on kw_sim_model.h and the register file; the register numbers are
 * written down here a second time, from Arm DDI 0479D, table 4-7, so that a slip in the driver's header shows.
 * CMSDK APB UART 동작 모델이다. kw_sim_model.h와 레지스터 파일에만 의존한다. 드라이버 헤더의 실수를 잡을 수 있도록 레지스터
 * 번호는 Arm DDI 0479D의 표 4-7에서 가져와 여기에도 직접 적는다. */
#include <string.h>
#include "cmsdk_uart_model.h"

#define DATA    0x00u
#define STATE   0x04u
#define   TXFULL  0x1u
#define   RXFULL  0x2u
#define   TXOVR   0x4u
#define   RXOVR   0x8u
#define CTRL    0x08u
#define   TXEN    0x01u
#define   RXEN    0x02u
#define   TXIE    0x04u
#define   RXIE    0x08u
#define   TXOVRIE 0x10u
#define   RXOVRIE 0x20u
#define   HSTM    0x40u
#define INT     0x0Cu
#define   TXINT   0x1u
#define   RXINT   0x2u
#define BAUDDIV 0x10u

static const struct kw_regdef defs[5] = {
    { .off = DATA,    .width = 4, .wo = 0xFFu },        /* on_read, on_write / on_read와 on_write 콜백 */
    { .off = STATE,   .width = 4, .wo = TXOVR | RXOVR },
    { .off = CTRL,    .width = 4, .rw = 0x7Fu },
    { .off = INT,     .width = 4, .wo = 0xFu },
    { .off = BAUDDIV, .width = 4, .rw = 0xFFFFFu },
};

static void bad(struct cmsdk_uart_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

static uint32_t ctrl_of(const struct cmsdk_uart_model *m) { return kw_regfile_get(&m->regs, CTRL); }

static void update_irq(struct cmsdk_uart_model *m)
{
    m->env->irq_set(m->env->host, m->rx_line, (m->request & RXINT) != 0u);
    m->env->irq_set(m->env->host, m->tx_line, (m->request & TXINT) != 0u);
}

static void raise(struct cmsdk_uart_model *m, uint32_t enable, uint32_t request)
{
    if ((ctrl_of(m) & enable) != 0u) {
        m->request |= request;
        m->events++;
    }
}

/* From the buffer into the shift register, and on to the wire, up to the present time.
 * 현재 시각까지 버퍼에서 시프트 레지스터를 거쳐 신호선으로 내보낸다. */
static void advance(struct cmsdk_uart_model *m)
{
    uint64_t now = m->env->now_us(m->env->host) * 1000u, start = now;
    uint64_t frame = 10u * (uint64_t)kw_regfile_get(&m->regs, BAUDDIV) * 1000000000u / m->clock_hz;

    for (;;) {
        if (m->shifting) {
            if (m->frozen || now < m->shift_end)
                return;
            m->shifting = 0;
            start = m->shift_end;
            if (m->out_count < CMSDK_UART_MODEL_OUT)
                m->out[(m->out_head + m->out_count++) % CMSDK_UART_MODEL_OUT] = m->shift;
        }
        if ((m->state & TXFULL) == 0u || (ctrl_of(m) & TXEN) == 0u)
            return;
        m->shift = m->tx_buf;
        m->shifting = 1;
        m->shift_end = start + frame;
        m->state &= ~TXFULL;
        raise(m, TXIE, TXINT);          /* the event: full to free / 가득 찬 버퍼가 비는 이벤트 */
    }
}

static uint32_t on_read(struct kw_regfile *f, uint32_t off, uint32_t val)
{
    struct cmsdk_uart_model *m = f->owner;

    if (off == STATE)
        return m->state;
    if (off == INT)
        return m->request;
    if (off != DATA)
        return val;
    if ((m->state & RXFULL) == 0u)
        bad(m, "cmsdk_uart: DATA read without a received byte", off, 0);
    m->state &= ~RXFULL;
    return m->rx_buf;
}

static void on_write(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t v)
{
    struct cmsdk_uart_model *m = f->owner;

    (void)old;
    if (off == DATA) {
        if ((m->state & TXFULL) != 0u) {
            bad(m, "cmsdk_uart: DATA written while the transmit buffer is full", off, v);
            m->state |= TXOVR;
        }
        if ((ctrl_of(m) & TXEN) == 0u)
            bad(m, "cmsdk_uart: DATA written while the transmitter is off", off, v);
        m->tx_buf = (uint8_t)v;
        m->state |= TXFULL;
    } else if (off == STATE) {
        m->state &= ~(v & (TXOVR | RXOVR));
    } else if (off == INT) {
        m->request &= ~v;
    } else if (off == CTRL) {
        if ((v & (TXEN | RXEN)) != 0u && kw_regfile_get(f, BAUDDIV) < 16u)
            bad(m, "cmsdk_uart: enabled with a divider below 16", off, kw_regfile_get(f, BAUDDIV));
    }
}

static int clocked(struct cmsdk_uart_model *m, uint32_t off)
{
    if (m->gate == NULL || (m->gate[m->gate_bit / 32u] >> (m->gate_bit % 32u) & 1u) != 0u)
        return 1;
    bad(m, "cmsdk_uart: register access while the clock is off", off, m->gate_bit);
    return 0;
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct cmsdk_uart_model *m = model;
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
    struct cmsdk_uart_model *m = model;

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

uint32_t cmsdk_uart_model_feed(void *model, uint8_t byte)
{
    struct cmsdk_uart_model *m = model;
    uint32_t was_free = (m->state & RXFULL) == 0u;

    if ((ctrl_of(m) & RXEN) == 0u)
        return 0;
    if (!was_free)
        m->state |= RXOVR;
    m->rx_buf = byte;                   /* the newer byte stays / 새로 들어온 바이트가 남는다. */
    m->state |= RXFULL;
    raise(m, RXIE, RXINT);
    update_irq(m);
    return was_free;
}

uint32_t cmsdk_uart_model_take(void *model, uint8_t *buf, uint32_t max)
{
    struct cmsdk_uart_model *m = model;
    uint32_t n;

    for (n = 0; n < max && m->out_count != 0u; n++) {
        buf[n] = m->out[m->out_head];
        m->out_head = (m->out_head + 1u) % CMSDK_UART_MODEL_OUT;
        m->out_count--;
    }
    return n;
}

void cmsdk_uart_model_freeze(void *model, int on)
{
    struct cmsdk_uart_model *m = model;

    m->frozen = on != 0;
    tick(model);
}

uint32_t cmsdk_uart_model_reg(const void *model, uint32_t off)
{
    return kw_regfile_get(&((const struct cmsdk_uart_model *)model)->regs, off);
}

void cmsdk_uart_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct cmsdk_uart_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->rx_line = cfg->irq[0];
    m->tx_line = cfg->irq[1];
    m->clock_hz = cfg->param[0] != 0u ? cfg->param[0] : 25000000u;
    m->gate = cfg->link[0];
    m->gate_bit = cfg->param[1];
    kw_regfile_init(&m->regs, defs, 5, m->val, env, m);
    m->regs.on_read = on_read;
    m->regs.on_write = on_write;
}

const struct kw_sim_model_ops cmsdk_uart_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc cmsdk_uart_model_desc = {
    "cmsdk_uart", sizeof(struct cmsdk_uart_model), &cmsdk_uart_model_ops, cmsdk_uart_model_init
};

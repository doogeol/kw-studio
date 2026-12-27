/* Behavioural model of the USART of the STM32F2. It depends only on kw_sim_model.h and the register file; the register numbers
 * are written down here a second time, from ST RM0033, so that a slip in the driver's header shows.
 * STM32F2의 USART 동작 모델이다. kw_sim_model.h와 레지스터 파일에만 의존한다. 드라이버 헤더의 실수를 찾아낼 수 있도록 ST
 * RM0033을 보고 레지스터 번호를 여기에 다시 적었다. */
#include <string.h>
#include "stm32_usart_model.h"

#define SR      0x00u
#define   PE      0x01u
#define   FE      0x02u
#define   NE      0x04u
#define   ORE     0x08u
#define   IDLE    0x10u
#define   RXNE    0x20u
#define   TC      0x40u
#define   TXE     0x80u
#define   ERRORS  (PE | FE | NE | ORE | IDLE)
#define DR      0x04u
#define BRR     0x08u
#define CR1     0x0Cu
#define   RE      0x0004u
#define   TE      0x0008u
#define   RXNEIE  0x0020u
#define   TCIE    0x0040u
#define   TXEIE   0x0080u
#define   M9      0x1000u
#define   UE      0x2000u
#define CR2     0x10u
#define   STOP2   0x2000u
#define CR3     0x14u

static const struct kw_regdef defs[6] = {
    { .off = SR,  .width = 4, .wo = 0x360u },           /* write 0 to clear: no driver here does
                                                         * 0을 쓰면 지워진다. 여기서는 어느 드라이버도 이 방식을 쓰지 않는다. */
    { .off = DR,  .width = 4, .wo = 0x1FFu },           /* on_read, on_write / on_read와 on_write 콜백 */
    { .off = BRR, .width = 4, .rw = 0xFFFFu },
    { .off = CR1, .width = 4, .rw = 0xBFFFu },
    { .off = CR2, .width = 4, .rw = 0x7F6Fu },
    { .off = CR3, .width = 4, .rw = 0x0FFFu },
};

static void bad(struct stm32_usart_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

static uint32_t cr1_of(const struct stm32_usart_model *m) { return kw_regfile_get(&m->regs, CR1); }
static int enabled(const struct stm32_usart_model *m, uint32_t bit) { return (cr1_of(m) & (UE | bit)) == (UE | bit); }

static void update_irq(struct stm32_usart_model *m)
{
    uint32_t e = cr1_of(m), on = 0;

    if ((e & UE) != 0u)
        on = ((e & TXEIE) != 0u ? m->sr & TXE : 0u) | ((e & TCIE) != 0u ? m->sr & TC : 0u) |
             ((e & RXNEIE) != 0u ? m->sr & (RXNE | ORE) : 0u);
    m->env->irq_set(m->env->host, m->line, on != 0u);
}

/* From DR into the shift register, and on to the wire, up to the present time.
 * DR에서 시프트 레지스터를 거쳐 회선으로 나가는 전송을 현재 시각까지 반영한다. */
static void advance(struct stm32_usart_model *m)
{
    uint64_t now = m->env->now_us(m->env->host) * 1000u, start = now;
    uint32_t bits = 10u + ((cr1_of(m) & M9) != 0u) + ((kw_regfile_get(&m->regs, CR2) & STOP2) != 0u);
    uint64_t frame = bits * (uint64_t)kw_regfile_get(&m->regs, BRR) * 1000000000u / m->clock_hz;

    for (;;) {
        if (m->shifting) {
            if (m->frozen || now < m->shift_end)
                return;
            m->shifting = 0;
            start = m->shift_end;
            if (m->out_count < STM32_USART_MODEL_OUT)
                m->out[(m->out_head + m->out_count++) % STM32_USART_MODEL_OUT] = m->shift;
            if ((m->sr & TXE) != 0u)
                m->sr |= TC;
        }
        if ((m->sr & TXE) != 0u || !enabled(m, TE))
            return;
        m->shift = m->tx_buf;
        m->shifting = 1;
        m->shift_end = start + frame;
        m->sr |= TXE;
    }
}

static uint32_t on_read(struct kw_regfile *f, uint32_t off, uint32_t val)
{
    struct stm32_usart_model *m = f->owner;
    uint32_t v = m->sr;

    if (off == SR) {
        m->sr_seen = v;
        if (m->late && (v & RXNE) != 0u) {
            m->late = 0;
            (void)stm32_usart_model_feed(m, m->late_byte, 0);
        }
        return v;
    }
    if (off != DR)
        return val;
    if ((v & RXNE) == 0u && (m->sr_seen & ERRORS) == 0u)
        bad(m, "stm32_usart: DR read with nothing to read or to clear", off, v);
    m->sr &= ~(RXNE | (m->sr_seen & ERRORS));
    m->sr_seen = 0;
    return m->rx_buf;
}

static void on_write(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t v)
{
    struct stm32_usart_model *m = f->owner;

    (void)old;
    if (off == SR) {
        bad(m, "stm32_usart: SR written", off, v);
    } else if (off == DR) {
        if ((m->sr & TXE) == 0u)
            bad(m, "stm32_usart: DR written while it is full", off, v);
        if (!enabled(m, TE))
            bad(m, "stm32_usart: DR written while the transmitter is off", off, v);
        m->tx_buf = (uint8_t)v;
        m->sr &= ~(TXE | (m->sr_seen & TC));            /* TC: only behind a read of SR that has shown it
                                                         * SR을 읽어 TC가 설정된 것을 확인한 뒤에만 TC를 지운다. */
        m->sr_seen &= ~TC;
    } else if (off == CR1 && (v & UE) != 0u && kw_regfile_get(f, BRR) < 16u) {
        bad(m, "stm32_usart: enabled with a divider below 16", off, kw_regfile_get(f, BRR));
    }
}

static int clocked(struct stm32_usart_model *m, uint32_t off)
{
    if (m->gate == NULL || (m->gate[m->gate_bit / 32u] >> (m->gate_bit % 32u) & 1u) != 0u)
        return 1;
    bad(m, "stm32_usart: register access while the clock is off", off, m->gate_bit);
    return 0;
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct stm32_usart_model *m = model;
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
    struct stm32_usart_model *m = model;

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

uint32_t stm32_usart_model_feed(void *model, uint8_t byte, uint32_t errors)
{
    struct stm32_usart_model *m = model;

    if (!enabled(m, RE))
        return 0;
    if ((m->sr & RXNE) != 0u) {
        m->sr |= ORE;                   /* the older byte stays / 먼저 도착한 바이트가 남는다. */
        update_irq(m);
        return 0;
    }
    m->rx_buf = (uint16_t)(byte | ((cr1_of(m) & M9) != 0u ? 0x100u : 0u));      /* a parity bit that the driver must drop
         * 드라이버가 버려야 하는 패리티 비트 */
    m->sr |= RXNE | (errors & (PE | FE));
    update_irq(m);
    return 1;
}

void stm32_usart_model_feed_late(void *model, uint8_t byte)
{
    struct stm32_usart_model *m = model;

    m->late = 1;
    m->late_byte = byte;
}

uint32_t stm32_usart_model_take(void *model, uint8_t *buf, uint32_t max)
{
    struct stm32_usart_model *m = model;
    uint32_t n;

    for (n = 0; n < max && m->out_count != 0u; n++) {
        buf[n] = m->out[m->out_head];
        m->out_head = (m->out_head + 1u) % STM32_USART_MODEL_OUT;
        m->out_count--;
    }
    return n;
}

void stm32_usart_model_freeze(void *model, int on)
{
    struct stm32_usart_model *m = model;

    m->frozen = on != 0;
    tick(model);
}

uint32_t stm32_usart_model_reg(const void *model, uint32_t off)
{
    const struct stm32_usart_model *m = model;

    return off == SR ? m->sr : kw_regfile_get(&m->regs, off);
}

void stm32_usart_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct stm32_usart_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->line = cfg->irq[0];
    m->clock_hz = cfg->param[0] != 0u ? cfg->param[0] : 60000000u;
    m->gate = cfg->link[0];
    m->gate_bit = cfg->param[1];
    m->sr = TXE | TC;
    kw_regfile_init(&m->regs, defs, 6, m->val, env, m);
    m->regs.on_read = on_read;
    m->regs.on_write = on_write;
}

const struct kw_sim_model_ops stm32_usart_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc stm32_usart_model_desc = {
    "stm32_usart", sizeof(struct stm32_usart_model), &stm32_usart_model_ops, stm32_usart_model_init
};

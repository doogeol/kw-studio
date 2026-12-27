/* Behavioural model of the MODEL SPI controller (xspi_model.h). It depends only on kw_sim_model.h, the register file and the
 * description of the registers.
 * 가상 SPI 컨트롤러(xspi_model.h)의 동작 모델이다. kw_sim_model.h와 레지스터 파일, 레지스터 설명에만 의존한다. */
#include <string.h>
#include <kw/reg.h>
#include "xspi_model.h"

#define CTRL            0x00u
#define CTRL_EN             0x00000001u
#define CTRL_CPHA           0x00000002u
#define CTRL_CPOL           0x00000004u
#define CTRL_LSBF           0x00000008u
#define CTRL_CSHIGH         0x00000010u
#define CTRL_CS             0x00000700u
#define CTRL_LINES          0x00003000u
#define CTRL_DIROUT         0x00004000u
#define CTRL_RXDIS          0x00008000u
#define CTRL_CSON           0x00010000u
#define CTRL_SETTLED        (CTRL_EN | CTRL_CPHA | CTRL_CPOL | CTRL_LSBF | CTRL_CSHIGH | CTRL_CS)
#define CTRL_PHASE          (CTRL_LINES | CTRL_DIROUT | CTRL_RXDIS)
#define CLKDIV          0x04u
#define DATA            0x08u
#define STATUS          0x0Cu
#define STATUS_BUSY         0x00000001u
#define STATUS_RXVALID      0x00000002u
#define STATUS_TXNF         0x00000004u
#define STATUS_RXOVR        0x00000008u
#define FIFOCFG         0x10u
#define FIFOCFG_RXDMAEN     0x00010000u
#define FIFOCFG_TXDMAEN     0x00020000u
#define CAPS            0x14u

static const struct kw_regdef xspi_defs[6] = {
    { .off = CTRL,    .width = 4, .rw = CTRL_SETTLED | CTRL_PHASE | CTRL_CSON },
    { .off = CLKDIV,  .width = 4, .rw = 0xFFFFu },
    { .off = DATA,    .width = 4, .wo = 0xFFu },
    { .off = STATUS,  .width = 4, .w1c = STATUS_RXOVR },
    { .off = FIFOCFG, .width = 4, .rw = 0x3F3Fu | FIFOCFG_RXDMAEN | FIFOCFG_TXDMAEN },
    { .off = CAPS,    .width = 4 },
};

static void bad(struct xspi_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

static uint32_t reg(const struct xspi_model *m, uint32_t off) { return kw_regfile_get(&m->regs, off); }
static uint32_t sck(const struct xspi_model *m) { return m->clock_hz / 2u / (reg(m, CLKDIV) + 1u); }
static struct spi_slave *selected(const struct xspi_model *m) { return m->slave[(reg(m, CTRL) & CTRL_CS) >> 8]; }
static void note(struct xspi_model *m, uint32_t v) { m->trace = (m->trace ^ v) * 16777619u; }

static void put(struct xspi_fifo *f, uint8_t v) { f->b[(f->head + f->n++) % XSPI_MODEL_FIFO] = v; }
static uint8_t take(struct xspi_fifo *f)
{
    uint8_t v = f->b[f->head];

    f->head = (f->head + 1u) % XSPI_MODEL_FIFO;
    f->n--;
    return v;
}

/* ---- the wire ----
 * 신호선 */
/* Eight bits on the lines in force; the byte that came in.
 * 현재 사용 중인 라인에서 여덟 비트를 전송하고 들어온 바이트를 반환한다. */
static uint8_t wire(struct xspi_model *m, uint8_t tx)
{
    uint32_t ctrl = reg(m, CTRL), sel = (ctrl & CTRL_LINES) >> 12, lines = 1u << sel, in = (ctrl & CTRL_DIROUT) == 0u;
    uint32_t mask = lines == 1u ? 1u : in ? 0u : (1u << lines) - 1u, i, lv, out, rx = 0u, bit;
    struct spi_slave *s = selected(m);

    for (i = 0; i < 8u; i += lines) {
        bit = ctrl & CTRL_LSBF ? i : 8u - lines - i;
        out = (uint32_t)tx >> bit & ((1u << lines) - 1u) & mask;
        lv = s != NULL && !m->lost ? s->clock(s, out | (~mask & 15u), mask) : 15u;
        rx |= (lines == 1u ? lv >> 1 & 1u : lv & ((1u << lines) - 1u)) << bit;
        m->clocks++;
        note(m, lines << 12 | mask << 8 | out << 4 | lv);
    }
    m->bytes++;
    return (uint8_t)rx;
}

/* Puts the next byte on the wire; from: when the wire became free.
 * 다음 바이트를 신호선에 올린다. from은 신호선이 비게 된 시각이다. */
static void start(struct xspi_model *m, uint64_t from)
{
    if (m->busy || m->tx.n == 0u || (reg(m, CTRL) & CTRL_EN) == 0u)
        return;
    m->busy = 1;
    m->shift = wire(m, take(&m->tx));
    m->done_at = from + (8000000u >> ((reg(m, CTRL) & CTRL_LINES) >> 12)) / sck(m);
}

/* Ends the bytes whose time has come, at most `most` of them.
 * 종료 시각에 도달한 바이트를 최대 most개까지 완료한다. */
static void run(struct xspi_model *m, uint32_t most)
{
    uint64_t now = m->env->now_us(m->env->host);

    while (most-- != 0u && m->busy && !m->stuck && !m->lost && now >= m->done_at) {
        m->busy = 0;
        if ((reg(m, CTRL) & (CTRL_RXDIS | CTRL_DIROUT)) == 0u) {
            if (m->rx.n < m->depth) {
                put(&m->rx, m->shift);
            } else {
                m->ovr = 1;
                m->overruns++;
            }
        }
        m->hold[0] -= m->hold[0] != 0u;
        m->hold[1] -= m->hold[1] != 0u;
        start(m, m->done_at);
    }
}

/* ---- what follows from the state: the status, the request lines ----
 * 현재 상태에 따라 상태 레지스터와 요청 라인 갱신 */
static void request(struct xspi_model *m, uint32_t side, int level)
{
    if (m->req[side] != 0u)
        m->env->req_set(m->env->host, m->req[side] - 1u,
                        level && m->regs.mode == KW_REGFILE_LIVE && m->hold[side] == 0u && m->served[side] < m->stop_after[side]);
}

static void update(struct xspi_model *m)
{
    uint32_t cfg = reg(m, FIFOCFG), en = reg(m, CTRL) & CTRL_EN;

    kw_regfile_set(&m->regs, STATUS, (m->busy || m->tx.n != 0u ? STATUS_BUSY : 0u) | (m->rx.n != 0u ? STATUS_RXVALID : 0u) |
                   (m->tx.n < m->depth ? STATUS_TXNF : 0u) | (m->ovr ? STATUS_RXOVR : 0u) | m->rx.n << 8 | m->tx.n << 16);
    request(m, 0, en != 0u && (cfg & FIFOCFG_RXDMAEN) != 0u && m->rx.n >= (cfg & 0x3Fu));
    request(m, 1, en != 0u && (cfg & FIFOCFG_TXDMAEN) != 0u && m->depth - m->tx.n >= (cfg >> 8 & 0x3Fu));
}

/* ---- registers ----
 * 레지스터 */
static uint32_t by_dma(const struct xspi_model *m) { return reg(m, FIFOCFG) & (FIFOCFG_RXDMAEN | FIFOCFG_TXDMAEN); }

static uint32_t on_read(struct kw_regfile *f, uint32_t off, uint32_t val)
{
    struct xspi_model *m = f->owner;

    if (off != DATA)
        return val;
    if (m->rx.n == 0u) {
        bad(m, "xspi: DATA read with the receive FIFO empty", off, reg(m, FIFOCFG));
        return 0xEEu;
    }
    m->served[0] += (reg(m, FIFOCFG) & FIFOCFG_RXDMAEN) != 0u;
    return take(&m->rx);
}

static void write_ctrl(struct xspi_model *m, uint32_t old, uint32_t now)
{
    uint32_t change = old ^ now, sel = (now & CTRL_LINES) >> 12;
    struct spi_slave *s = m->slave[(old & CTRL_CS) >> 8];

    if ((now & CTRL_EN) == 0u) {                            /* everything stops at once / 모두 즉시 멈춘다. */
        if ((now & CTRL_CSON) != 0u)
            bad(m, "xspi: chip select without EN", old, now);
        m->busy = 0;
        m->rx.n = m->tx.n = 0u;
    } else {
        if ((m->busy || m->tx.n != 0u) && !m->stuck && !m->lost && (change & (CTRL_PHASE | CTRL_CSON)) != 0u)
            bad(m, "xspi: lines, direction or chip select changed while a byte is on the wire", old, now);
        if ((change & CTRL_SETTLED) != 0u && ((old | now) & CTRL_CSON) != 0u)
            bad(m, "xspi: mode or chip select number changed while selected", old, now);
        if ((change & CTRL_CSON) != 0u && (now & CTRL_CSON) == 0u && m->rx.n != 0u)
            bad(m, "xspi: chip select released with bytes in the receive FIFO", m->rx.n, now);
        if ((change & CTRL_CSON) != 0u && by_dma(m) != 0u)
            bad(m, "xspi: chip select changed while a DMA request is on", reg(m, FIFOCFG), now);
        if (sel > 2u || 1u << sel > m->lines || (sel == 0u && (now & CTRL_DIROUT) != 0u))
            bad(m, "xspi: data lines that there are not, or a direction of one line", now, m->lines);
        if ((now & CTRL_RXDIS) != 0u && !m->rxdis)
            bad(m, "xspi: RXDIS, which this instance has not", now, 0u);
    }
    if ((change & CTRL_CSON) == 0u)
        return;
    if ((now & CTRL_CSON) != 0u) {
        m->selects++;
        if ((m->closed >> ((now & CTRL_CS) >> 8) & 1u) != 0u)
            bad(m, "xspi: a chip select that is closed was asserted", (now & CTRL_CS) >> 8, m->closed);
        s = selected(m);
        m->lost = m->lose != 0u && --m->lose == 0u;
        note(m, (now & CTRL_SETTLED) | 0x80000000u);
        note(m, sck(m));
        if (s != NULL && !m->lost)
            s->select(s, 1, (now & CTRL_CPHA ? 1u : 0u) | (now & CTRL_CPOL ? 2u : 0u) | (now & CTRL_CSHIGH ? 4u : 0u) |
                      (now & CTRL_LSBF ? 8u : 0u), sck(m));
    } else {
        note(m, 0x40000000u);
        if (s != NULL && !m->lost)
            s->select(s, 0, 0u, 0u);
        m->lost = 0;
    }
}

static void on_write(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t v)
{
    struct xspi_model *m = f->owner;

    if (off == CTRL) {
        write_ctrl(m, old, v);
    } else if (off == CLKDIV) {
        m->setups++;
        if ((reg(m, CTRL) & CTRL_CSON) != 0u)
            bad(m, "xspi: CLKDIV written while selected", old, v);
    } else if (off == STATUS) {
        m->ovr = m->ovr && (v & STATUS_RXOVR) == 0u;
    } else if (off == FIFOCFG) {
        if (((v & FIFOCFG_RXDMAEN) != 0u && ((v & 0x3Fu) == 0u || (v & 0x3Fu) > m->depth)) ||
            ((v & FIFOCFG_TXDMAEN) != 0u && ((v >> 8 & 0x3Fu) == 0u || (v >> 8 & 0x3Fu) > m->depth)))
            bad(m, "xspi: a request that never rises, or always", v, m->depth);
    } else if (off == DATA) {
        if (m->tx.n >= m->depth || (reg(m, CTRL) & CTRL_CSON) == 0u) {
            bad(m, "xspi: DATA written with the transmit FIFO full or without chip select", v, reg(m, STATUS));
            return;
        }
        m->served[1] += (reg(m, FIFOCFG) & FIFOCFG_TXDMAEN) != 0u;
        put(&m->tx, (uint8_t)v);
        start(m, m->env->now_us(m->env->host));
    }
}

/* ---- accesses and time ----
 * 접근과 시간 */
/* The CPU takes 32 bits of DATA, a DMA controller one byte.
 * CPU는 DATA에서 32비트를 가져가고 DMA 컨트롤러는 한 바이트를 가져간다. */
static uint32_t data_width(struct xspi_model *m, uint32_t off, uint32_t width, uint32_t enable)
{
    if (off == DATA && width != 1u && (reg(m, FIFOCFG) & enable) != 0u)
        bad(m, "xspi: DATA used by the CPU while the DMA request of that side is on", enable, 0u);
    return off == DATA && width == 1u ? 4u : width;
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct xspi_model *m = model;
    uint32_t v;

    if (m->regs.mode == KW_REGFILE_LIVE && by_dma(m) == 0u) {
        run(m, ~0u);
        update(m);
    }
    v = kw_regfile_read(&m->regs, off, m->regs.mode == KW_REGFILE_LIVE ? data_width(m, off, width, FIFOCFG_RXDMAEN) : width);
    if (m->regs.mode == KW_REGFILE_LIVE)
        update(m);
    return v;
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    struct xspi_model *m = model;

    if (m->regs.mode != KW_REGFILE_LIVE)
        return;
    if (by_dma(m) == 0u)
        run(m, ~0u);
    kw_regfile_write(&m->regs, off, data_width(m, off, width, FIFOCFG_TXDMAEN), v);
    update(m);
}

static void tick(void *model)
{
    struct xspi_model *m = model;

    if (m->regs.mode != KW_REGFILE_LIVE || by_dma(m) == 0u)
        return;
    run(m, m->depth / 2u);
    update(m);
}

static void fault(struct xspi_model *m, uint8_t mode)
{
    struct spi_slave *s = selected(m);

    if (s != NULL && (reg(m, CTRL) & CTRL_CSON) != 0u)
        s->select(s, 0, 0u, 0u);        /* the pin is pulled up on the board / 보드에서 이 핀을 풀업한다. */
    m->regs.mode = mode;
    request(m, 0, 0);
    request(m, 1, 0);
}
void xspi_model_kill(void *model) { fault(model, KW_REGFILE_DEAD); }
void xspi_model_freeze(void *model) { fault(model, KW_REGFILE_FROZEN); }

void xspi_model_attach(struct xspi_model *m, uint32_t cs, struct spi_slave *s) { m->slave[cs] = s; }

void xspi_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct xspi_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->clock_hz = cfg->param[0];
    m->lines = cfg->param[1] != 0u ? cfg->param[1] : 1u;
    m->depth = cfg->param[2] != 0u ? cfg->param[2] : 16u;
    m->rxdis = cfg->param[3] == 0u;
    m->req[0] = cfg->param[4];
    m->req[1] = cfg->param[5];
    m->stop_after[0] = m->stop_after[1] = ~0u;
    m->slave[0] = cfg->link[0];
    m->slave[1] = cfg->link[1];
    kw_regfile_init(&m->regs, xspi_defs, 6, m->val, env, m);
    kw_regfile_set(&m->regs, CAPS, m->depth | (m->lines >= 4u ? 2u : m->lines >> 1) << 8 | m->rxdis << 10);
    m->regs.on_read = on_read;
    m->regs.on_write = on_write;
    update(m);
}

const struct kw_sim_model_ops xspi_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc xspi_model_desc = { "xspi", sizeof(struct xspi_model), &xspi_model_ops, xspi_model_init };

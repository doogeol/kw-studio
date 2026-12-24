/* Behavioural model of the MODEL SPI controller (xspi_model.h). It depends only on kw_sim_model.h, the register file and the
 * description of the registers. */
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
#define CTRL_IN             0x00004000u
#define CTRL_CSON           0x00010000u
#define CTRL_SETTLED        (CTRL_EN | CTRL_CPHA | CTRL_CPOL | CTRL_LSBF | CTRL_CSHIGH | CTRL_CS)
#define CLKDIV          0x04u
#define DATA            0x08u
#define STATUS          0x0Cu
#define STATUS_BUSY         0x00000001u
#define STATUS_RXVALID      0x00000002u

static const struct kw_regdef xspi_defs[4] = {
    { .off = CTRL,   .width = 4, .rw = CTRL_SETTLED | CTRL_LINES | CTRL_IN | CTRL_CSON },
    { .off = CLKDIV, .width = 4, .rw = 0xFFFFu },
    { .off = DATA,   .width = 4, .wo = 0xFFu },
    { .off = STATUS, .width = 4 },
};

static void bad(struct xspi_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

static uint32_t reg(const struct xspi_model *m, uint32_t off) { return kw_regfile_get(&m->regs, off); }
static uint32_t sck(const struct xspi_model *m) { return m->clock_hz / 2u / (reg(m, CLKDIV) + 1u); }
static struct spi_slave *selected(const struct xspi_model *m) { return m->slave[(reg(m, CTRL) & CTRL_CS) >> 8]; }

static void status(struct xspi_model *m)
{
    kw_regfile_set(&m->regs, STATUS, m->busy ? STATUS_BUSY : reg(m, STATUS) & STATUS_RXVALID);
}

static void complete(struct xspi_model *m)
{
    if (m->busy && !m->stuck && !m->lost && m->regs.mode == KW_REGFILE_LIVE && m->env->now_us(m->env->host) >= m->done_at) {
        m->busy = 0;
        kw_regfile_set(&m->regs, STATUS, STATUS_RXVALID);
    }
}

/* Eight bits on the lines in force; the byte that came in. */
static uint8_t wire(struct xspi_model *m, uint8_t tx)
{
    uint32_t ctrl = reg(m, CTRL), sel = (ctrl & CTRL_LINES) >> 12, lines = 1u << sel, in = (ctrl & CTRL_IN) != 0u;
    uint32_t mask = lines == 1u ? 1u : in ? 0u : (1u << lines) - 1u, i, lv, out, rx = 0u, bit;
    struct spi_slave *s = selected(m);

    for (i = 0; i < 8u; i += lines) {
        bit = ctrl & CTRL_LSBF ? i : 8u - lines - i;
        out = (uint32_t)tx >> bit & ((1u << lines) - 1u) & mask;
        lv = s != NULL && !m->lost ? s->clock(s, out | (~mask & 15u), mask) : 15u;
        rx |= (lines == 1u ? lv >> 1 & 1u : lv & ((1u << lines) - 1u)) << bit;
        m->clocks++;
    }
    return lines == 1u || in ? (uint8_t)rx : 0xFFu;
}

static uint32_t on_read(struct kw_regfile *f, uint32_t off, uint32_t val)
{
    struct xspi_model *m = f->owner;

    if (off != DATA)
        return val;
    if ((reg(m, STATUS) & STATUS_RXVALID) == 0u)
        bad(m, "xspi: DATA read without a received byte", off, 0);
    kw_regfile_set(f, STATUS, 0u);
    return m->rx;
}

static void write_ctrl(struct xspi_model *m, uint32_t old, uint32_t now)
{
    uint32_t change = old ^ now;
    struct spi_slave *s = m->slave[(old & CTRL_CS) >> 8];

    if (m->busy && !m->stuck && !m->lost)
        bad(m, "xspi: CTRL written while a byte is on the wire", old, now);
    if ((change & CTRL_SETTLED) != 0u && ((old | now) & CTRL_CSON) != 0u && (now & CTRL_EN) != 0u)
        bad(m, "xspi: mode or chip select number changed while selected", old, now);
    if ((now & CTRL_LINES) >> 12 > 2u || 1u << ((now & CTRL_LINES) >> 12) > m->lines)
        bad(m, "xspi: more data lines than there are", now, m->lines);
    if ((now & CTRL_CSON) != 0u && (now & CTRL_EN) == 0u)
        bad(m, "xspi: chip select without EN", old, now);
    if ((change & CTRL_CSON) == 0u)
        return;
    if ((now & CTRL_CSON) != 0u) {
        m->selects++;
        s = selected(m);
        m->lost = m->lose != 0u && --m->lose == 0u;
        if (s != NULL && !m->lost)
            s->select(s, 1, (now & CTRL_CPHA ? 1u : 0u) | (now & CTRL_CPOL ? 2u : 0u) | (now & CTRL_CSHIGH ? 4u : 0u) |
                      (now & CTRL_LSBF ? 8u : 0u), sck(m));
    } else {
        m->busy = 0;
        kw_regfile_set(&m->regs, STATUS, 0u);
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
    } else if (off == DATA) {
        if (m->busy || (reg(m, CTRL) & CTRL_CSON) == 0u || (reg(m, STATUS) & STATUS_RXVALID) != 0u) {
            bad(m, "xspi: DATA written while busy, without chip select or before the last byte was read", v, reg(m, STATUS));
            return;
        }
        m->bytes++;
        m->rx = wire(m, (uint8_t)v);
        m->busy = 1;
        m->done_at = m->env->now_us(m->env->host) + (8000000u >> ((reg(m, CTRL) & CTRL_LINES) >> 12)) / sck(m);
        status(m);
    }
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct xspi_model *m = model;

    complete(m);
    return kw_regfile_read(&m->regs, off, width);
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    struct xspi_model *m = model;

    complete(m);
    kw_regfile_write(&m->regs, off, width, v);
}

static void fault(struct xspi_model *m, uint8_t mode)
{
    struct spi_slave *s = selected(m);

    if (s != NULL && (reg(m, CTRL) & CTRL_CSON) != 0u)
        s->select(s, 0, 0u, 0u);        /* the pin is pulled up on the board */
    m->regs.mode = mode;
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
    m->slave[0] = cfg->link[0];
    m->slave[1] = cfg->link[1];
    kw_regfile_init(&m->regs, xspi_defs, 4, m->val, env, m);
    m->regs.on_read = on_read;
    m->regs.on_write = on_write;
}

const struct kw_sim_model_ops xspi_model_ops = { rd, wr, NULL };
const struct kw_sim_model_desc xspi_model_desc = { "xspi", sizeof(struct xspi_model), &xspi_model_ops, xspi_model_init };

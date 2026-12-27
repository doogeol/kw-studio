/* See dmadev_model.h.
 * dmadev_model.h를 참고한다. */
#include <string.h>
#include "dmadev_model.h"

static void violation(struct dmadev_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

/* The levels of one direction. count: units in the receive FIFO, free places of the transmit FIFO.
 * 한 방향의 신호 레벨이다. count는 수신의 경우 FIFO에 든 단위 수이고 송신의 경우 FIFO의 빈자리 수다. */
static void lines(struct dmadev_model *m, const struct dmadev_fifo *f, uint32_t count)
{
    m->env->req_set(m->env->host, f->line, f->on && count >= m->threshold);
    m->env->req_set(m->env->host, f->line + 1u, f->on && m->singles && count >= 1u);
}

static void update(struct dmadev_model *m)
{
    lines(m, &m->rx, m->rx.fill);
    lines(m, &m->tx, m->depth - m->tx.fill);
}

static void update_irq(struct dmadev_model *m)
{
    m->env->irq_set(m->env->host, m->irq, m->status != 0u);
}

static void put(struct dmadev_model *m, struct dmadev_fifo *f, uint32_t v)
{
    f->unit[(f->first + f->fill++) % m->depth] = v;
}

static uint32_t take(struct dmadev_model *m, struct dmadev_fifo *f)
{
    uint32_t v = f->unit[f->first];

    f->first = (f->first + 1u) % m->depth;
    f->fill--;
    return v;
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct dmadev_model *m = model;
    uint32_t v = 0;

    if (off == DMADEV_DATA && width == m->width) {
        if (m->rx.fill == 0u) {
            m->unpaced++;
            violation(m, "dmadev: read of the empty receive FIFO, units read before", m->reads, width);
        } else {
            v = take(m, &m->rx);
            m->reads++;
        }
        update(m);
    } else if (off == DMADEV_CTRL && width == 4u) {
        v = m->threshold << 8 | (m->tx.on ? DMADEV_CTRL_TX_REQ : 0u) | (m->rx.on ? DMADEV_CTRL_RX_REQ : 0u);
    } else if (off == DMADEV_STATUS && width == 4u) {
        v = m->status;
    } else {
        violation(m, "dmadev: read of another width or of no register, offset", off, width);
    }
    return v;
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    struct dmadev_model *m = model;

    if (off == DMADEV_DATA && width == m->width) {
        if (m->tx.fill == m->depth) {
            m->unpaced++;
            violation(m, "dmadev: write to the full transmit FIFO, units written before", m->writes, width);
        } else {
            put(m, &m->tx, v);
            m->writes++;
        }
    } else if (off == DMADEV_CTRL && width == 4u) {
        uint32_t threshold = (v & DMADEV_CTRL_THRESHOLD) >> 8;

        if (threshold == 0u || threshold > m->depth ||
            (v & ~(DMADEV_CTRL_THRESHOLD | DMADEV_CTRL_RX_REQ | DMADEV_CTRL_TX_REQ)) != 0u)
            violation(m, "dmadev: CTRL with a reserved bit or a threshold that the FIFO does not have", v, m->depth);
        else
            m->threshold = threshold;
        m->rx.on = (v & DMADEV_CTRL_RX_REQ) != 0u;
        m->tx.on = (v & DMADEV_CTRL_TX_REQ) != 0u;
    } else if (off == DMADEV_STATUS && width == 4u) {
        m->status &= ~v;
        update_irq(m);
    } else {
        violation(m, "dmadev: write of another width or to no register, offset", off, width);
    }
    update(m);
}

void dmadev_shape(struct dmadev_model *m, uint32_t width, uint32_t depth, uint32_t threshold)
{
    if ((width != 1u && width != 2u && width != 4u) || depth == 0u || depth > DMADEV_DEPTH_MAX || threshold == 0u ||
        threshold > depth) {
        violation(m, "dmadev: no such unit, depth or threshold", depth, threshold);
        return;
    }
    m->width = width;
    m->depth = depth;
    m->threshold = threshold;
    m->rx.first = m->rx.fill = m->tx.first = m->tx.fill = 0u;
    update(m);
}

uint32_t dmadev_feed(struct dmadev_model *m, const void *data, uint32_t units)
{
    const uint8_t *p = data;
    uint32_t n, i, v;

    for (n = 0; n < units && m->rx.fill < m->depth; n++) {
        for (v = 0, i = 0; i < m->width; i++)
            v |= (uint32_t)*p++ << (8u * i);
        put(m, &m->rx, v);
    }
    update(m);
    return n;
}

uint32_t dmadev_drain(struct dmadev_model *m, void *buf, uint32_t max_units)
{
    uint8_t *p = buf;
    uint32_t n, i, v;

    for (n = 0; n < max_units && m->tx.fill != 0u; n++) {
        v = take(m, &m->tx);
        for (i = 0; i < m->width; i++)
            *p++ = (uint8_t)(v >> (8u * i));
    }
    update(m);
    return n;
}

void dmadev_requests(struct dmadev_model *m, int rx_on, int tx_on)
{
    m->rx.on = rx_on != 0;
    m->tx.on = tx_on != 0;
    update(m);
}

void dmadev_singles(struct dmadev_model *m, int on)
{
    m->singles = on != 0;
    update(m);
}

void dmadev_error(struct dmadev_model *m)
{
    m->status |= DMADEV_STATUS_ERR;
    update_irq(m);
}

uint32_t dmadev_count(const struct dmadev_model *m, enum dmadev_what what)
{
    return what == DMADEV_READS ? m->reads : what == DMADEV_WRITES ? m->writes : m->unpaced;
}

void dmadev_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct dmadev_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->irq = cfg->irq[0];
    m->rx.line = cfg->param[3];
    m->tx.line = cfg->param[4];
    m->singles = 1;
    m->width = 4u;                  /* valid values, for a description that dmadev_shape() refuses
                                     * dmadev_shape()가 설명을 거부할 때 쓸 유효한 값 */
    m->depth = m->threshold = 1u;
    dmadev_shape(m, cfg->param[0], cfg->param[1], cfg->param[2]);
}

const struct kw_sim_model_ops dmadev_model_ops = { rd, wr, NULL };
const struct kw_sim_model_desc dmadev_model_desc = {
    "dmadev", sizeof(struct dmadev_model), &dmadev_model_ops, dmadev_model_init
};

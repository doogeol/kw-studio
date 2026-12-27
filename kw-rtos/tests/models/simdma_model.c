/* See simdma_model.h.
 * simdma_model.h를 참고한다. */
#include <string.h>
#include "simdma_model.h"

#define STEP 64u                    /* units per channel and tick at the most / 채널마다 한 틱에 처리하는 최대 단위 수 */

static void violation(struct simdma_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

static uint32_t width_of(const struct simdma_chan *c) { return 1u << ((c->ctrl & SIMDMA_CTRL_WIDTH) >> 2); }

static uint32_t active(const struct simdma_model *m)
{
    uint32_t i, v = 0;

    for (i = 0; i < m->nchan; i++)
        v |= (uint32_t)m->ch[i].active << i;
    return v;
}

static void update_irq(struct simdma_model *m)
{
    m->env->irq_set(m->env->host, m->irq, (m->conf & SIMDMA_CONF_ON) != 0u && (m->done | m->err) != 0u);
}

/* One unit between the FIFO and the bus. Memory in one access, the register of a peripheral with the width of the unit.
 * FIFO와 버스 사이에서 한 단위를 옮긴다. 메모리는 한 번에 접근하고 주변 장치 레지스터는 단위 폭으로 접근한다. */
static int bus_read(struct simdma_model *m, uint32_t addr, uint8_t *unit, uint32_t width, int peripheral)
{
    uint32_t i, v;

    if (!peripheral)
        return m->env->mem_read(m->env->host, addr, unit, width);
    if (m->env->master_read(m->env->host, addr, width, &v) < 0)
        return -1;
    for (i = 0; i < width; i++)
        unit[i] = (uint8_t)(v >> (8u * i));
    return 0;
}

static int bus_write(struct simdma_model *m, uint32_t addr, const uint8_t *unit, uint32_t width, int peripheral)
{
    uint32_t i, v = 0;

    if (!peripheral)
        return m->env->mem_write(m->env->host, addr, unit, width);
    for (i = 0; i < width; i++)
        v |= (uint32_t)unit[i] << (8u * i);
    return m->env->master_write(m->env->host, addr, width, v);
}

static void end_channel(struct simdma_chan *c)
{
    c->active = 0;
    c->aborting = 0;
    c->fill = c->next = 0u;
}

/* Units of the next burst, 0: the peripheral asks for nothing. A burst request moves a whole burst; what is left at the end
 * goes by single requests.
 * 다음 버스트의 단위 수다. 0이면 주변 장치가 요청한 것이 없다. 버스트 요청은 버스트 전체를 옮기고 끝에 남는 양은 단일 요청으로
 * 처리한다. */
static uint32_t next_burst(struct simdma_model *m, const struct simdma_chan *c)
{
    uint32_t burst = (c->ctrl & SIMDMA_CTRL_BURST) >> 8;
    uint32_t line = m->req_first + 2u * ((c->ctrl & SIMDMA_CTRL_REQ) >> 16);

    if ((c->ctrl & SIMDMA_CTRL_DIR) == 0u)
        return burst < c->left ? burst : c->left;
    if (c->left >= burst)
        return m->env->req_get(m->env->host, line) ? burst : 0u;
    return m->env->req_get(m->env->host, line + 1u) ? 1u : 0u;
}

/* At most one unit of one channel. 1: something has moved. A channel whose abort is not confirmed goes on.
 * 한 채널에서 최대 한 단위를 옮긴다. 1이면 데이터를 옮겼다. 중단을 확인하지 않은 채널은 계속 동작한다. */
static int move(struct simdma_model *m, uint32_t n)
{
    struct simdma_chan *c = &m->ch[n];
    uint32_t dir = c->ctrl & SIMDMA_CTRL_DIR, width = width_of(c), i;
    int failed = 0;

    if (!c->active || m->budget == 0u || c->left == 0u)
        return 0;
    if (c->fill == 0u) {
        uint32_t burst = next_burst(m, c);

        if (burst == 0u)
            return 0;
        for (i = 0; i < burst && !failed; i++) {
            failed = bus_read(m, c->src, c->fifo + i * width, width, dir == 2u) < 0;
            c->src += c->ctrl & SIMDMA_CTRL_SRC_INC ? width : 0u;
        }
        c->fill = burst;
        c->next = 0u;
    }
    if (!failed)
        failed = bus_write(m, c->dst, c->fifo + c->next * width, width, dir == 1u) < 0;
    m->progress++;
    if (failed) {
        m->err |= 1u << n;
        end_channel(c);
        return 1;
    }
    c->dst += c->ctrl & SIMDMA_CTRL_DST_INC ? width : 0u;
    c->left--;
    if (m->budget != ~0u)
        m->budget--;
    if (++c->next == c->fill)
        c->fill = 0u;
    if (c->left == 0u) {
        m->done |= 1u << n;
        if (c->ctrl & SIMDMA_CTRL_RING) {
            c->src = c->src0;
            c->dst = c->dst0;
            c->left = c->left0;
        } else {
            end_channel(c);
        }
    }
    return 1;
}

static void tick(void *model)
{
    struct simdma_model *m = model;
    uint32_t n, i;

    for (n = 0; n < m->nchan; n++) {
        if (m->ch[n].aborting && !m->stuck) {
            end_channel(&m->ch[n]);
            m->progress++;
        }
        for (i = 0; i < STEP && move(m, n); i++)
            ;
    }
    update_irq(m);
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct simdma_model *m = model;
    uint32_t n = (off - SIMDMA_CH(0)) / 0x20u;

    if (width != 4u)
        violation(m, "simdma: access that is not 32 bits wide, offset", off, width);
    else if (off >= SIMDMA_CH(0) && n < m->nchan)
        switch ((off - SIMDMA_CH(0)) % 0x20u) {
        case SIMDMA_CH_SRC:  return m->ch[n].src;
        case SIMDMA_CH_DST:  return m->ch[n].dst;
        case SIMDMA_CH_LEFT: return m->ch[n].left;
        case SIMDMA_CH_CTRL: return m->ch[n].ctrl;
        default: violation(m, "simdma: read of no register, offset", off, n);
        }
    else if (off >= SIMDMA_ID && off < SIMDMA_ID + 16u)
        return SIMDMA_ID_VALUE >> (2u * (off - SIMDMA_ID)) & 0xFFu;
    else
        switch (off) {
        case SIMDMA_CAPS:    return m->nchan | (m->bus64 ? SIMDMA_CAPS_BUS64 : 0u) | m->bursts << 8 | m->burst_bytes << 16;
        case SIMDMA_CONF:    return m->conf;
        case SIMDMA_DONE:    return m->done;
        case SIMDMA_ERR:     return m->err;
        case SIMDMA_ACTIVE:  return active(m);
        default: violation(m, "simdma: read of no register, offset", off, 0);
        }
    return 0u;
}

static void start(struct simdma_model *m, uint32_t n)
{
    struct simdma_chan *c = &m->ch[n];
    uint32_t width = width_of(c), burst = (c->ctrl & SIMDMA_CTRL_BURST) >> 8;

    if (c->active) {
        m->overruns++;
        violation(m, "simdma: start of a running channel", n, 0);
        return;
    }
    if (!(m->conf & SIMDMA_CONF_ON))
        violation(m, "simdma: start while the controller is off", n, 0);
    if (c->left == 0u || (width == 8u && !m->bus64) || ((c->src | c->dst) & (width - 1u)) != 0u ||
        (c->ctrl & SIMDMA_CTRL_DIR) == 3u || burst == 0u || burst > SIMDMA_BURST)
        violation(m, "simdma: start with a bad length, unit, address, direction or burst", n, c->ctrl);
    c->src0 = c->src;
    c->dst0 = c->dst;
    c->left0 = c->left;
    c->fill = c->next = 0u;
    c->active = 1;
}

static void channel_write(struct simdma_model *m, uint32_t n, uint32_t reg, uint32_t v)
{
    struct simdma_chan *c = &m->ch[n];

    if (reg == SIMDMA_CH_CMD) {
        if (v == SIMDMA_CMD_START) {
            start(m, n);
        } else if (v == SIMDMA_CMD_ABORT) {
            if (c->active && m->stuck)
                c->aborting = 1;
            else
                end_channel(c);
        } else {
            violation(m, "simdma: no such command", n, v);
        }
        return;
    }
    if (c->active) {
        violation(m, "simdma: write to a register of a running channel", n, reg);
        return;
    }
    switch (reg) {
    case SIMDMA_CH_SRC:  c->src = v; break;
    case SIMDMA_CH_DST:  c->dst = v; break;
    case SIMDMA_CH_LEFT: c->left = v; break;
    case SIMDMA_CH_CTRL: c->ctrl = v; break;
    default: violation(m, "simdma: write to no register of the channel", n, reg);
    }
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    struct simdma_model *m = model;
    uint32_t n = (off - SIMDMA_CH(0)) / 0x20u;

    if (width != 4u)
        violation(m, "simdma: access that is not 32 bits wide, offset", off, width);
    else if (off >= SIMDMA_CH(0) && n < m->nchan)
        channel_write(m, n, (off - SIMDMA_CH(0)) % 0x20u, v);
    else
        switch (off) {
        case SIMDMA_CONF:
            if (v == 0u && active(m) != 0u)
                violation(m, "simdma: switched off while channels run", active(m), 0);
            m->conf = v & SIMDMA_CONF_ON;
            break;
        case SIMDMA_DONE: m->done &= ~v; break;
        case SIMDMA_ERR:  m->err &= ~v; break;
        default: violation(m, "simdma: write to no register, offset", off, v);
        }
    update_irq(m);
}

void simdma_budget(struct simdma_model *m, uint32_t units) { m->budget = units; }
void simdma_stuck(struct simdma_model *m, int on) { m->stuck = on != 0; }
uint64_t simdma_progress(const struct simdma_model *m) { return m->progress; }

void simdma_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct simdma_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->irq = cfg->irq[0];
    m->nchan = cfg->param[0] <= SIMDMA_CHANNELS ? cfg->param[0] : SIMDMA_CHANNELS;
    m->bursts = cfg->param[1];
    m->burst_bytes = cfg->param[2];
    m->bus64 = cfg->param[3];
    m->req_first = cfg->param[4];
    m->budget = ~0u;
}

const struct kw_sim_model_ops simdma_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc simdma_model_desc = {
    "simdma", sizeof(struct simdma_model), &simdma_model_ops, simdma_model_init
};

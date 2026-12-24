/* See pl080_model.h. */
#include <string.h>
#include "pl080_model.h"

/* The names of the manual, written down a second time on purpose: a wrong number in the driver must not be wrong here, too. */
enum {
    INT_STATUS = 0x000, INT_TC_STATUS = 0x004, INT_TC_CLEAR = 0x008, INT_ERR_STATUS = 0x00C, INT_ERR_CLEAR = 0x010,
    RAW_TC_STATUS = 0x014, RAW_ERR_STATUS = 0x018, ENBLD_CHNS = 0x01C, CONFIGURATION = 0x030, SYNC = 0x034,
    CHANNELS = 0x100, SRC = 0x00, DST = 0x04, LLI = 0x08, CONTROL = 0x0C, CHANNEL_CONFIG = 0x10,
    PERIPH_ID = 0xFE0, CELL_ID = 0xFF0
};
#define CTRL_I          (1u << 31)
#define CTRL_DI         (1u << 27)
#define CTRL_SI         (1u << 26)
#define CTRL_MASTERS    (3u << 24)          /* D and S: 1 = AHB master 2 */
#define CTRL_COUNT      0xFFFu
#define CFG_E           (1u << 0)
#define CFG_ACTIVE      (1u << 17)          /* read only */
#define CFG_IE          (1u << 14)
#define CFG_ITC         (1u << 15)
#define CFG_ALLOWED     0x0000FBDFu         /* without Halt and Lock, which this model does not have, and the reserved bits */
#define ALL_WRITTEN     0x0Fu               /* source, destination, LLI, Control */

static void violation(struct pl080_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

static uint32_t flow_of(const struct pl080_model_chan *c)  { return c->run >> 11 & 7u; }
static uint32_t width_of(const struct pl080_model_chan *c) { return 1u << (c->ctrl >> 18 & 7u); }
static uint32_t burst_of(const struct pl080_model_chan *c)
{
    uint32_t code = c->ctrl >> 12 & 7u;

    return code == 0u ? 1u : 2u << code;
}

/* One bit per channel whose Configuration has `bit`. */
static uint32_t channels_with(const struct pl080_model *m, uint32_t bit)
{
    uint32_t i, v = 0u;

    for (i = 0u; i < m->nchan; i++)
        v |= (uint32_t)((m->ch[i].cfg & bit) != 0u) << i;
    return v;
}

static uint32_t enabled(const struct pl080_model *m)
{
    uint32_t i, v = 0u;

    for (i = 0u; i < m->nchan; i++)
        v |= (uint32_t)m->ch[i].on << i;
    return v;
}

static uint32_t tc_status(const struct pl080_model *m)  { return m->raw_tc & channels_with(m, CFG_ITC); }
static uint32_t err_status(const struct pl080_model *m) { return m->raw_err & channels_with(m, CFG_IE); }

static void update_irq(struct pl080_model *m)
{
    uint32_t tc = tc_status(m), err = err_status(m);

    if (m->irq[0] != 0u)
        m->env->irq_set(m->env->host, m->irq[0], (tc | err) != 0u);
    if (m->irq[1] != 0u)
        m->env->irq_set(m->env->host, m->irq[1], tc != 0u);
    if (m->irq[2] != 0u)
        m->env->irq_set(m->env->host, m->irq[2], err != 0u);
}

static void switch_off(struct pl080_model_chan *c)
{
    c->on = c->ended = c->aborting = 0u;
    c->cfg &= ~CFG_E;
    c->fill = c->burst = 0u;
}

static void bus_error(struct pl080_model *m, uint32_t n)
{
    m->raw_err |= 1u << n;
    switch_off(&m->ch[n]);
}

/* ---- one block ------------------------------------------------------------------------------------- */
/* The rules for the four words that describe a block, in the registers or in a list item. */
static void check_block(struct pl080_model *m, uint32_t n)
{
    struct pl080_model_chan *c = &m->ch[n];
    uint32_t width = c->ctrl >> 18 & 7u, flow = flow_of(c);

    if (width > 2u || width != (c->ctrl >> 21 & 7u))
        violation(m, "pl080: a width above 32 bits, or two widths, channel and Control", n, c->ctrl);
    if ((c->ctrl >> 12 & 7u) != (c->ctrl >> 15 & 7u))
        violation(m, "pl080: two burst sizes, channel and Control", n, c->ctrl);
    if (((c->src | c->dst) & (width_of(c) - 1u)) != 0u)
        violation(m, "pl080: an address that is not aligned to the unit", c->src, c->dst);
    if ((flow == 1u && (c->ctrl & CTRL_DI) != 0u) || (flow == 2u && (c->ctrl & CTRL_SI) != 0u))
        violation(m, "pl080: the address of a peripheral that advances, channel and Control", n, c->ctrl);
    if ((c->lli & 2u) != 0u || c->lli > 0xFFFFFFF1u)
        violation(m, "pl080: a bad address of a list item, channel and LLI", n, c->lli);
    if ((m->id >> 27 & 1u) == 0u && ((c->ctrl & CTRL_MASTERS) != 0u || (c->lli & 1u) != 0u))
        violation(m, "pl080: AHB master 2 of a controller with one master, channel and Control", n, c->ctrl);
    c->left = c->unread = c->ctrl & CTRL_COUNT;
    c->ctrl &= ~CTRL_COUNT;
    c->fill = c->burst = 0u;
    c->ended = 0u;
}

/* What follows the terminal count of a block. */
static void next_block(struct pl080_model *m, uint32_t n)
{
    struct pl080_model_chan *c = &m->ch[n];
    uint8_t b[16];
    uint32_t i, word[4] = { 0u, 0u, 0u, 0u };

    m->count[PL080_COUNT_PROGRESS]++;
    if (c->lli == 0u) {
        switch_off(c);
        return;
    }
    if (m->env->mem_read(m->env->host, c->lli & ~3u, b, sizeof b) < 0) {
        bus_error(m, n);
        return;
    }
    for (i = 0u; i < sizeof b; i++)
        word[i / 4u] |= (uint32_t)b[i] << (8u * (i % 4u));
    c->src = word[0];
    c->dst = word[1];
    c->lli = word[2];
    c->ctrl = word[3];
    m->count[PL080_COUNT_ITEMS]++;
    check_block(m, n);
}

static void end_block(struct pl080_model *m, uint32_t n)
{
    struct pl080_model_chan *c = &m->ch[n];

    if (flow_of(c) != 0u)
        m->count[PL080_COUNT_TC_PULSES]++;
    if ((c->ctrl & CTRL_I) != 0u || m->knob[PL080_KNOB_TC_EVERY_BLOCK] != 0u)
        m->raw_tc |= 1u << n;
    c->ended = 1u;
    c->wait = m->knob[PL080_KNOB_TC_LEAD];
    if (c->wait == 0u)
        next_block(m, n);
}

/* Memory in one access, the register of a peripheral with the width of the unit. -1: bus error. */
static int fetch_unit(struct pl080_model *m, struct pl080_model_chan *c)
{
    uint32_t width = width_of(c), i, v;
    uint8_t *unit = c->fifo[c->fill];

    if (flow_of(c) != 2u) {
        if (m->env->mem_read(m->env->host, c->src, unit, width) < 0)
            return -1;
    } else {
        if (m->env->master_read(m->env->host, c->src, width, &v) < 0)
            return -1;
        for (i = 0u; i < width; i++)
            unit[i] = (uint8_t)(v >> (8u * i));
    }
    c->fill++;
    c->unread--;
    c->src += (c->ctrl & CTRL_SI) != 0u ? width : 0u;
    m->count[PL080_COUNT_PROGRESS]++;
    return 0;
}

static int store_unit(struct pl080_model *m, struct pl080_model_chan *c)
{
    uint32_t width = width_of(c), i, v = 0u;
    int r;

    if (flow_of(c) != 1u) {
        r = m->env->mem_write(m->env->host, c->dst, c->fifo[0], width);
    } else {
        for (i = 0u; i < width; i++)
            v |= (uint32_t)c->fifo[0][i] << (8u * i);
        r = m->env->master_write(m->env->host, c->dst, width, v);
    }
    if (r < 0)
        return -1;
    memmove(c->fifo[0], c->fifo[1], sizeof c->fifo - sizeof c->fifo[0]);
    c->fill--;
    c->left--;
    c->dst += (c->ctrl & CTRL_DI) != 0u ? width : 0u;
    m->count[PL080_COUNT_UNITS]++;
    m->count[PL080_COUNT_PROGRESS]++;
    if (m->knob[PL080_KNOB_BUDGET] != ~0u)
        m->knob[PL080_KNOB_BUDGET]--;
    return 0;
}

static int request(struct pl080_model *m, uint32_t line, uint32_t kind)
{
    return m->env->req_get(m->env->host, m->req_first + 2u * line + kind);
}

/* Units that a request of the peripheral lets the channel move now. 0: it asks for nothing that counts. */
static uint32_t granted(struct pl080_model *m, const struct pl080_model_chan *c)
{
    uint32_t burst = burst_of(c);

    if (flow_of(c) == 1u) {         /* to a peripheral: burst requests only, also for a short rest */
        if (!request(m, c->run >> 6 & 15u, 0u))
            return 0u;
        return burst < c->left ? burst : c->left;
    }
    /* From a peripheral: a burst request while a whole burst is owed, then single ones. */
    if (c->unread < burst || m->knob[PL080_KNOB_SREQ_EARLY] != 0u) {
        if (request(m, c->run >> 1 & 15u, 1u))
            return 1u;
        if (c->unread < burst)
            return 0u;
    }
    return request(m, c->run >> 1 & 15u, 0u) ? burst : 0u;
}

/* Writes at most one unit, after the reads that come before it. 0: the channel can do nothing. */
static int move(struct pl080_model *m, uint32_t n)
{
    struct pl080_model_chan *c = &m->ch[n];
    uint32_t flow = flow_of(c), before = m->count[PL080_COUNT_PROGRESS];
    int r = 0;

    if (!c->on || c->ended || c->left == 0u || m->knob[PL080_KNOB_BUDGET] == 0u)
        return 0;                   /* a block of 0 units never ends */
    if (flow != 0u && c->burst == 0u && (flow == 1u || c->unread != 0u))
        c->burst = granted(m, c);
    if (flow == 2u) {
        while (r == 0 && c->burst != 0u && c->fill < PL080_MODEL_FIFO) {
            r = fetch_unit(m, c);
            c->burst--;
        }
    } else if (flow == 1u || c->fill == 0u) {       /* to a peripheral the controller reads ahead, before any request */
        while (r == 0 && c->unread != 0u && c->fill < PL080_MODEL_FIFO)
            r = fetch_unit(m, c);
    }
    if (r == 0 && c->fill != 0u && (flow != 1u || c->burst != 0u)) {
        c->burst -= flow == 1u ? 1u : 0u;
        r = store_unit(m, c);
        if (r == 0 && c->left == 0u)
            end_block(m, n);
    }
    if (r < 0) {
        bus_error(m, n);
        m->count[PL080_COUNT_PROGRESS]++;
    }
    return m->count[PL080_COUNT_PROGRESS] != before;
}

/* A tick of a channel that is being switched off. */
static void abort_tick(struct pl080_model *m, uint32_t n)
{
    struct pl080_model_chan *c = &m->ch[n];

    m->count[PL080_COUNT_PROGRESS]++;
    if (c->fill != 0u) {            /* the access that was on the bus */
        if (store_unit(m, c) < 0)
            m->raw_err |= 1u << n;
        c->fill = 0u;
    }
    if (--c->wait == 0u)
        switch_off(c);
}

static void tick(void *model)
{
    struct pl080_model *m = model;
    uint32_t n, i;

    for (n = 0u; n < m->nchan; n++) {
        struct pl080_model_chan *c = &m->ch[n];

        if (c->aborting && m->knob[PL080_KNOB_DISABLE_DELAY] != ~0u) {
            abort_tick(m, n);
            continue;
        }
        if (c->ended)
            next_block(m, n);
        for (i = 0u; i < m->knob[PL080_KNOB_STEP] && move(m, n); i++)
            ;
    }
    update_irq(m);
}

/* ---- registers ------------------------------------------------------------------------------------- */
static uint32_t channel_read(struct pl080_model *m, uint32_t n, uint32_t reg)
{
    const struct pl080_model_chan *c = &m->ch[n];

    switch (reg) {
    case SRC:            return c->src;
    case DST:            return c->dst;
    case LLI:            return c->lli;
    case CONTROL:        return c->ctrl | c->left;
    case CHANNEL_CONFIG: return c->cfg | (c->fill != 0u ? CFG_ACTIVE : 0u);
    default:             violation(m, "pl080: read of a reserved offset of a channel", n, reg);
    }
    return 0u;
}

static uint32_t global_read(struct pl080_model *m, uint32_t off)
{
    static const uint8_t cell[4] = { 0x0D, 0xF0, 0x05, 0xB1 };

    if (off >= CELL_ID && off < CELL_ID + 16u)
        return cell[(off - CELL_ID) / 4u];
    if (off >= PERIPH_ID && off < PERIPH_ID + 16u)
        return m->id >> (2u * (off - PERIPH_ID)) & 0xFFu;
    switch (off) {
    case INT_STATUS:     return tc_status(m) | err_status(m);
    case INT_TC_STATUS:  return tc_status(m);
    case INT_ERR_STATUS: return err_status(m);
    case RAW_TC_STATUS:  return m->raw_tc;
    case RAW_ERR_STATUS: return m->raw_err;
    case ENBLD_CHNS:     return enabled(m);
    case CONFIGURATION:  return m->config;
    case SYNC:           return m->sync;
    default:             violation(m, "pl080: read of a register that a driver must not read, offset", off, 0u);
    }
    return 0u;
}

/* Behind every access of the CPU: the time between a terminal count and what follows it. */
static void access_done(struct pl080_model *m)
{
    uint32_t n;

    for (n = 0u; n < m->nchan; n++) {
        struct pl080_model_chan *c = &m->ch[n];

        if (c->ended && c->wait != 0u && --c->wait == 0u && c->lli == 0u)
            switch_off(c);          /* the next item is fetched in a tick: only there the model may use the bus */
    }
    update_irq(m);
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct pl080_model *m = model;
    uint32_t v = 0u, n = (off - CHANNELS) / 0x20u, echo = m->echo;

    m->echo = 0u;
    if (width != 4u) {
        violation(m, "pl080: access that is not 32 bits wide, offset", off, width);
    } else if (off >= CHANNELS && n < m->nchan) {
        v = channel_read(m, n, (off - CHANNELS) % 0x20u);
    } else {
        v = global_read(m, off);
        if (m->knob[PL080_KNOB_ERRATUM_756021] != 0u && (v | echo) != v) {
            v |= echo;
            m->count[PL080_COUNT_CORRUPTED]++;
        }
    }
    access_done(m);
    return v;
}

static void start(struct pl080_model *m, uint32_t n)
{
    struct pl080_model_chan *c = &m->ch[n];

    if ((m->config & 1u) == 0u)
        violation(m, "pl080: channel enabled while the controller is off", n, 0u);
    if (c->written != ALL_WRITTEN)
        violation(m, "pl080: channel enabled, but not programmed completely since it ran last, channel and registers", n, c->written);
    c->run = c->cfg;
    if ((c->run & ~CFG_ALLOWED) != 0u || flow_of(c) > 2u)
        violation(m, "pl080: Configuration with a reserved bit, Halt, Lock or another flow control, channel", n, c->cfg);
    check_block(m, n);
    c->written = 0u;
    c->on = 1u;
}

static void configure(struct pl080_model *m, uint32_t n, uint32_t v)
{
    struct pl080_model_chan *c = &m->ch[n];
    uint32_t delay = m->knob[PL080_KNOB_DISABLE_DELAY];

    if (c->on && (v & CFG_E) != 0u) {
        m->count[PL080_COUNT_E_WRITES]++;
        violation(m, "pl080: E = 1 written to a channel that is on (erratum 756020), channel", n, v);
        return;
    }
    c->cfg = v & ~CFG_ACTIVE;
    if ((v & CFG_E) != 0u) {
        start(m, n);
    } else if (c->on && delay == 0u) {
        switch_off(c);
    } else if (c->on) {
        c->aborting = 1u;
        c->wait = delay;
        if (delay != ~0u && c->fill > 1u)
            c->fill = 1u;           /* what is in the FIFO is lost */
    }
}

static void channel_write(struct pl080_model *m, uint32_t n, uint32_t reg, uint32_t v)
{
    struct pl080_model_chan *c = &m->ch[n];

    if (reg == CHANNEL_CONFIG) {
        configure(m, n, v);
        return;
    }
    if (c->on) {
        violation(m, "pl080: write to a register of a channel that is on, channel and offset", n, reg);
        return;
    }
    switch (reg) {
    case SRC:     c->src = v; break;
    case DST:     c->dst = v; break;
    case LLI:     c->lli = v; break;
    case CONTROL: c->ctrl = v; c->left = 0u; break;
    default:      violation(m, "pl080: write to a reserved offset of a channel", n, reg); return;
    }
    c->written |= (uint8_t)(1u << reg / 4u);
}

static void global_write(struct pl080_model *m, uint32_t off, uint32_t v)
{
    uint32_t all = (1u << m->nchan) - 1u;

    switch (off) {
    case INT_TC_CLEAR:
    case INT_ERR_CLEAR:
        if ((v & ~all) != 0u)
            violation(m, "pl080: clear of a channel that does not exist, offset and value", off, v);
        if (off == INT_TC_CLEAR)
            m->raw_tc &= ~v;
        else
            m->raw_err &= ~v;
        break;
    case CONFIGURATION:
        if ((v & ~1u) != 0u)
            violation(m, "pl080: a reserved bit or a big-endian master in Configuration", v, 0u);
        if ((v & 1u) == 0u && enabled(m) != 0u)
            violation(m, "pl080: controller switched off while channels are on", enabled(m), 0u);
        m->config = v & 7u;
        break;
    case SYNC:
        if (v > 0xFFFFu)
            violation(m, "pl080: a reserved bit in Sync", v, 0u);
        m->sync = v & 0xFFFFu;
        break;
    default:
        violation(m, "pl080: write to a register that a driver must not write, offset", off, v);
    }
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    struct pl080_model *m = model;
    uint32_t n = (off - CHANNELS) / 0x20u, reg = (off - CHANNELS) % 0x20u, old = 0u;

    m->echo = 0u;
    if (width != 4u) {
        violation(m, "pl080: access that is not 32 bits wide, offset", off, width);
    } else if (off >= CHANNELS && n < m->nchan) {
        if (reg <= CHANNEL_CONFIG)
            old = channel_read(m, n, reg);
        channel_write(m, n, reg, v);
        m->echo = old;
    } else {
        global_write(m, off, v);
    }
    access_done(m);
}

/* ---- for the test ---------------------------------------------------------------------------------- */
void pl080_model_set(struct pl080_model *m, enum pl080_knob knob, uint32_t value)
{
    uint32_t n;

    m->knob[knob] = value;
    if (knob != PL080_KNOB_DISABLE_DELAY || value == ~0u)
        return;
    for (n = 0u; n < m->nchan; n++) {
        if (m->ch[n].aborting && value == 0u)
            switch_off(&m->ch[n]);
        else if (m->ch[n].aborting)
            m->ch[n].wait = value;
    }
}

uint32_t pl080_model_get(const struct pl080_model *m, enum pl080_count what) { return m->count[what]; }

void pl080_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct pl080_model *m = model;
    uint32_t i, id2 = cfg->param[2] != 0u ? cfg->param[2] : 0x14u;
    uint32_t id3 = cfg->param[3] != 0u ? cfg->param[3] : cfg->param[0] == 0x81u ? 0x00u : 0x0Au;

    memset(m, 0, sizeof *m);
    m->env = env;
    for (i = 0u; i < 3u; i++)
        m->irq[i] = cfg->irq[i];
    m->id = cfg->param[0] | 0x10u << 8 | id2 << 16 | id3 << 24;
    m->req_first = cfg->param[1];
    m->nchan = 2u << (id3 & 7u) < PL080_MODEL_CHANNELS ? 2u << (id3 & 7u) : PL080_MODEL_CHANNELS;
    m->knob[PL080_KNOB_STEP] = 64u;
    m->knob[PL080_KNOB_BUDGET] = ~0u;
}

const struct kw_sim_model_ops pl080_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc pl080_model_desc = {
    "pl080", sizeof(struct pl080_model), &pl080_model_ops, pl080_model_init
};

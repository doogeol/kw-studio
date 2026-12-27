/* See dma250_model.h. The names of registers and fields are those of the manual.
 * dma250_model.h를 참고한다. 레지스터와 필드 이름은 설명서와 같다. */
#include <string.h>
#include "dma250_model.h"

#define STEP 256u                       /* units per channel and tick at the most / 채널마다 한 틱에 처리하는 최대 단위 수 */

#define BIT(n)          (1u << (n))
#define CMD_ENABLE      BIT(0)
#define CMD_STOP        BIT(3)
#define STAT_DONE       BIT(16)
#define STAT_ERR        BIT(17)
#define STAT_DISABLED   BIT(18)
#define STAT_STOPPED    BIT(19)
#define STAT_FLAGS      0x000F0000u
#define STAT_DSTWAIT    BIT(25)
#define STAT_SRCWAIT    BIT(24)
#define INTR_ALL        0x0000070Fu
#define ERR_BUS         BIT(0)
#define ERR_CFG         BIT(1)
#define ERR_CTX         BIT(8)
#define ERR_REGVAL      BIT(25)
#define ERR_CONFLICT    BIT(26)
#define CTRL_SRCTRIG    BIT(25)
#define CTRL_DSTTRIG    BIT(26)
#define CTRL_MASK       0x1F7C0FF7u
#define CTRL_RESET      0x00200200u
#define TRANSCFG_MASK   0x000F0FFFu
#define TRANSCFG_RESET  0x000F0400u
#define TRIG_MASK       0x00FF0F00u
#define UNIT_IDLE       BIT(17)
#define UNIT_CTXERR     BIT(20)
#define UNIT_CTRL_MASK  0xF000001Fu
#define CHCFG_PRIV      BIT(17)

static void violation(struct dma250_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

/* ---- interrupts ----
 * ---- 인터럽트 */
static uint32_t pending(const struct dma250_model *m)
{
    uint32_t n, v = 0u;

    for (n = 0; n < m->nchan; n++)
        v |= (uint32_t)((m->ch[n].status & INTR_ALL) != 0u) << n;
    return v;
}

static uint32_t unit_status(const struct dma250_model *m)
{
    return m->status | (m->status >> 16 & m->ctrl & 0xEu) | (uint32_t)(pending(m) != 0u && (m->ctrl & 1u) != 0u);
}

static void update_irq(struct dma250_model *m)
{
    uint32_t n, p = pending(m);

    if (m->irq_comb != 0u)
        m->env->irq_set(m->env->host, m->irq_comb, (unit_status(m) & 0xFu) != 0u);
    if (m->irq_chan != 0u)
        for (n = 0; n < m->nchan; n++)
            m->env->irq_set(m->env->host, m->irq_chan + n, (int)(p >> n & 1u));
}

/* A flag rises, and its interrupt with it if that is enabled at this moment.
 * 플래그가 올라가며 그 시점에 해당 인터럽트가 활성화돼 있으면 함께 발생한다. */
static void raise(struct dma250_model_chan *c, uint32_t flags)
{
    c->status |= flags | (flags >> 16 & c->intren);
}

/* ---- the life of a channel ----
 * 채널의 수명 주기 */
static void clear_registers(struct dma250_model *m, uint32_t n)
{
    struct dma250_model_chan *c = &m->ch[n], old = *c;

    memset(c, 0, sizeof *c);
    c->ctrl = CTRL_RESET;
    c->srccfg = c->dstcfg = TRANSCFG_RESET;
    c->chcfg = old.chcfg;
    c->valid = old.valid;
}

static void disable(struct dma250_model *m, struct dma250_model_chan *c)
{
    uint32_t n;

    c->enabled = c->stopping = c->ending = 0;
    c->fill = 0u;
    c->status &= ~(STAT_SRCWAIT | STAT_DSTWAIT | 0x300u);
    for (n = 0; n < m->nchan && !m->ch[n].enabled; n++)
        ;
    if (n == m->nchan)
        m->status |= UNIT_IDLE;
    m->progress++;
}

static void fail(struct dma250_model *m, struct dma250_model_chan *c, uint32_t info, uint32_t flags)
{
    c->errinfo = info;
    raise(c, STAT_ERR | flags);
    disable(m, c);
}

static uint32_t unit_of(const struct dma250_model_chan *c) { return 1u << (c->ctrl & 7u); }
static uint32_t inc_of(uint32_t half) { return (uint32_t)(int32_t)(int16_t)half; }

static void enable(struct dma250_model *m, uint32_t n)
{
    struct dma250_model_chan *c = &m->ch[n];
    uint32_t trig = c->ctrl & (CTRL_SRCTRIG | CTRL_DSTTRIG), cfg;

    c->status &= ~(STAT_FLAGS | 0xFu);
    c->errinfo = 0u;
    c->src0 = c->src;
    c->dst0 = c->dst;
    c->n0 = c->nsrc;
    c->first = c->fill = c->block = 0u;
    c->checked = 0;
    c->enabled = 1;
    m->progress++;
    if ((c->inc & 0xFFFFu) == 0u && (c->srccfg & 0xF00FFu) != 0u)
        violation(m, "dma250: the source does not advance, but its attributes are not those of a device, channel", n, c->srccfg);
    if ((c->inc >> 16) == 0u && (c->dstcfg & 0xF00FFu) != 0u)
        violation(m, "dma250: the destination does not advance, but its attributes are not those of a device, channel", n, c->dstcfg);
    if (trig == 0u)
        return;
    cfg = trig == CTRL_SRCTRIG ? c->srctrig : c->dsttrig;
    if (trig == (CTRL_SRCTRIG | CTRL_DSTTRIG) || (cfg & 0xF00u) != 0xA00u)
        violation(m, "dma250: triggers on both sides, or no hardware trigger with DMAC flow control: not modelled, channel", n, cfg);
    if (n >= m->ntrig)
        violation(m, "dma250: the trigger inputs of this channel are not wired, channel", n, m->ntrig);
}

/* The configuration check, which comes behind the first trigger. 0, or the bits for CH_ERRINFO.
 * 첫 트리거 뒤에 설정을 검사한다. 결과는 0 또는 CH_ERRINFO에 넣을 비트다. */
static uint32_t check(struct dma250_model *m, const struct dma250_model_chan *c)
{
    uint32_t reload = c->ctrl >> 18 & 7u, done = c->ctrl >> 21 & 3u;

    if (m->cfgerr) {
        m->cfgerr = 0;
        return ERR_CFG | ERR_REGVAL;
    }
    if ((c->ctrl & 7u) > m->bus_log2 || c->nsrc != c->ndst || (c->ctrl >> 9 & 7u) > 1u || done == 2u ||
        (reload != 0u && (reload & 1u) == 0u))
        return ERR_CFG | ERR_REGVAL;
    if ((c->ctrl & (CTRL_SRCTRIG | CTRL_DSTTRIG)) != 0u && ((c->ctrl >> 9 & 7u) == 0u || c->nsrc == 0u))
        return ERR_CFG | ERR_CONFLICT;
    return 0u;
}

/* The command has written its last unit.
 * 명령의 마지막 단위를 썼다. */
static void end_command(struct dma250_model *m, struct dma250_model_chan *c)
{
    uint32_t reload = c->ctrl >> 18 & 7u, done = c->ctrl >> 21 & 3u;
    int again = (c->autocfg & BIT(16)) != 0u;

    if (!c->ending && (done == 3u || (done == 1u && !again)))
        raise(c, STAT_DONE);
    if (m->done_early && !again && !c->ending) {
        c->ending = 1;
        m->progress++;
        return;
    }
    if (reload != 0u)
        c->nsrc = c->ndst = c->n0;
    if ((reload & 2u) != 0u)
        c->src = c->src0;
    if ((reload & 4u) != 0u)
        c->dst = c->dst0;
    if (!again) {
        disable(m, c);
        return;
    }
    c->block = 0u;
    c->checked = 0;
    m->progress++;
}

/* One unit between the FIFO and the bus. Memory: any shape of access. Not memory: one access of the size of the unit.
 * FIFO와 버스 사이에서 한 단위를 옮긴다. 메모리에는 어떤 형태로든 접근할 수 있다. 그 외에는 단위 크기로 한 번만 접근한다. */
static int bus(struct dma250_model *m, uint32_t addr, uint8_t *unit, uint32_t size, int is_write)
{
    uint32_t v = 0, i;
    int r;

    if (addr >= 0x80000000u)
        return is_write ? m->env->mem_write(m->env->host, addr, unit, size) : m->env->mem_read(m->env->host, addr, unit, size);
    if (size > 4u) {
        violation(m, "dma250: a register of a peripheral as wide as this does not exist here, address", addr, size);
        return -1;
    }
    for (i = 0; is_write && i < size; i++)
        v |= (uint32_t)unit[i] << (8u * i);
    r = is_write ? m->env->master_write(m->env->host, addr, size, v) : m->env->master_read(m->env->host, addr, size, &v);
    for (i = 0; !is_write && i < size; i++)
        unit[i] = (uint8_t)(v >> (8u * i));
    return r;
}

/* The answer to the request of the peripheral: units of the block that starts now, 0: none, or it is denied.
 * 주변 장치 요청에 대한 응답이다. 지금 시작하는 블록의 단위 수이며 0이면 시작할 블록이 없거나 요청이 거부됐다. */
static uint32_t request(struct dma250_model *m, uint32_t n)
{
    const struct dma250_model_chan *c = &m->ch[n];
    int src = (c->ctrl & CTRL_SRCTRIG) != 0u;
    uint32_t line = m->req_first + 4u * n + (src ? 0u : 2u);
    uint32_t left = src ? c->nsrc : c->ndst, size = ((src ? c->srctrig : c->dsttrig) >> 16 & 0xFFu) + 1u;
    int block = m->env->req_get(m->env->host, line), single = m->env->req_get(m->env->host, line + 1u);

    if (m->single_only) {
        single = single || block;
        block = 0;
    }
    if (left == 0u)
        return block || single;         /* it starts a command that then fails its check
                                         * 명령을 시작하지만 뒤이은 검사에서 실패한다. */
    if (block)
        return left < size ? left : size;
    if (single && (size == 1u || left < size))
        return 1u;
    return 0u;                          /* a single request while a whole block is left is denied
                                         * 블록 하나가 온전히 남아 있으면 단일 요청은 거부된다. */
}

/* One step of a running channel. 0: it can do nothing now.
 * 실행 중인 채널의 한 단계다. 0이면 지금은 할 수 있는 일이 없다. */
static int move(struct dma250_model *m, uint32_t n)
{
    struct dma250_model_chan *c = &m->ch[n];
    uint32_t trig = c->ctrl & (CTRL_SRCTRIG | CTRL_DSTTRIG), size = unit_of(c), wait, info;
    int copy = (c->ctrl >> 9 & 7u) == 1u;

    if (!c->enabled || c->stopping || c->ending)
        return 0;
    if (trig != 0u && c->block == 0u && (!c->checked || (trig == CTRL_SRCTRIG ? c->nsrc : c->ndst) != 0u)) {
        c->block = request(m, n);
        wait = trig == CTRL_SRCTRIG ? STAT_SRCWAIT : STAT_DSTWAIT;
        c->status &= ~(wait | wait >> 16);
        if (c->block == 0u)
            raise(c, wait);
        /* the first request starts the command; later ones pace their side only
         * 첫 요청은 명령을 시작하고 이후 요청은 해당 방향의 전송만 조절한다. */
        if (c->block == 0u && !c->checked)
            return 0;
    }
    if (!c->checked) {
        info = check(m, c);
        if (info != 0u) {
            fail(m, c, info, 0u);
            return 0;
        }
        c->checked = 1;
    }
    if (!copy || c->ndst == 0u) {
        end_command(m, c);
        return 1;
    }
    /* a write first: it makes room
     * 공간을 확보하려고 쓰기를 먼저 한다. */
    if (c->fill != 0u && m->budget != 0u && (trig != CTRL_DSTTRIG || c->block != 0u)) {
        if (bus(m, c->dst & ~(size - 1u), c->fifo[c->first], size, 1) != 0) {
            fail(m, c, ERR_BUS, STAT_STOPPED);
            return 0;
        }
        c->first = (c->first + 1u) % DMA250_MODEL_FIFO;
        c->fill--;
        c->ndst--;
        c->dst += inc_of(c->inc >> 16) * size;
        c->block -= trig == CTRL_DSTTRIG;
        if (m->budget != ~0u)
            m->budget--;
        m->progress++;
        if (c->ndst == 0u)
            end_command(m, c);
        return 1;
    }
    if (c->nsrc != 0u && c->fill < m->fifo && (trig != CTRL_SRCTRIG || c->block != 0u)) {
        if (bus(m, c->src & ~(size - 1u), c->fifo[(c->first + c->fill) % DMA250_MODEL_FIFO], size, 0) != 0) {
            fail(m, c, ERR_BUS, STAT_STOPPED);
            return 0;
        }
        c->fill++;
        c->nsrc--;
        c->src += inc_of(c->inc & 0xFFFFu) * size;
        c->block -= trig == CTRL_SRCTRIG;
        m->progress++;
        return 1;
    }
    return 0;
}

/* The accesses to the context memory that a write of CNTXBASE brings.
 * CNTXBASE에 쓸 때 발생하는 컨텍스트 메모리 접근 */
static void init_context(struct dma250_model *m)
{
    uint32_t off;

    m->init_pending = 0;
    m->progress++;
    for (off = 0; off < m->nchan * DMA250_MODEL_CONTEXT; off += 4u)
        if (m->env->master_write(m->env->host, m->cntxbase + off, 4u, 0u) != 0) {
            m->context_dead = 1;
            return;
        }
}

static void context_error(struct dma250_model *m, uint32_t n)
{
    m->context_hit &= ~BIT(n);
    m->status |= UNIT_CTXERR;
    fail(m, &m->ch[n], ERR_CTX, 0u);
}

/* Stop requests, and what is left of the end of a command.
 * 정지 요청과 명령 종료 시 남은 처리 */
static void settle(struct dma250_model *m, uint32_t n)
{
    struct dma250_model_chan *c = &m->ch[n];

    if (!c->enabled)
        return;
    if (c->ending) {
        end_command(m, c);
        return;
    }
    if (m->context_dead || (m->context_hit & BIT(n)) != 0u) {
        context_error(m, n);
        return;
    }
    if ((m->status & UNIT_CTXERR) != 0u && !c->stopping) {
        c->stopping = 1;
        c->stop_ticks = 0u;
    }
    if (!c->stopping || m->stop_delay == ~0u)
        return;
    m->progress++;
    if (++c->stop_ticks >= m->stop_delay) {
        raise(c, STAT_STOPPED);
        disable(m, c);                  /* what is in the FIFO is lost: the halves of CH_XSIZE differ
                                         * FIFO의 데이터는 사라진다. CH_XSIZE의 상하위 절반이 서로 다르다. */
    }
}

static uint32_t enabled_map(const struct dma250_model *m)
{
    uint32_t n, v = 0u;

    for (n = 0; n < m->nchan; n++)
        v |= (uint32_t)m->ch[n].enabled << n;
    return v;
}

static void tick(void *model)
{
    struct dma250_model *m = model;
    uint32_t n, i, prio;

    if (m->init_pending)
        init_context(m);
    for (n = 0; n < m->nchan; n++)
        settle(m, n);
    for (prio = enabled_map(m) != 0u ? 16u : 0u; prio-- > 0u; )
        for (n = 0; n < m->nchan; n++)
            if (m->ch[n].enabled && (m->ch[n].ctrl >> 4 & 15u) == prio)
                for (i = 0; i < 2u * STEP && move(m, n); i++)
                    ;
    update_irq(m);
}

/* ---- registers ----
 * 레지스터 */
static uint32_t channel_read(struct dma250_model *m, uint32_t n, uint32_t reg)
{
    const struct dma250_model_chan *c = &m->ch[n];

    switch (reg) {
    case 0x00: return (c->enabled ? CMD_ENABLE : 0u) | (c->stopping ? CMD_STOP : 0u);
    case 0x04: return c->status;
    case 0x08: return c->intren;
    case 0x0C: return c->ctrl;
    case 0x10: return c->src;
    case 0x18: return c->dst;
    case 0x20: return c->ndst << 16 | c->nsrc;
    case 0x28: return c->srccfg;
    case 0x2C: return c->dstcfg;
    case 0x30: return c->inc;
    case 0x4C: return c->srctrig;
    case 0x50: return c->dsttrig;
    case 0x74: return c->autocfg;
    case 0x78: return c->linkaddr;
    case 0x90: return c->errinfo;
    case 0xC8: return 0x3A00043Bu;
    case 0xCC: return 0u;
    case 0xF8: return 0xFu << 26 | m->bus_log2 << 22 | 31u << 16 | (m->fifo - 1u);
    case 0xFC: return 0x300u | (m->ntrig != 0u ? 0x70u : 0u);
    default:
        violation(m, "dma250: read of no register of a channel, offset", reg, n);
        return 0u;
    }
}

/* The frame of channel n can be used.
 * 채널 n의 프레임을 쓸 수 있다. */
static int frame_ok(struct dma250_model *m, uint32_t n, uint32_t off)
{
    if (n >= m->nchan) {
        violation(m, "dma250: frame of a channel that does not exist, channel", n, off);
        return 0;
    }
    if (!m->ch[n].valid)
        violation(m, "dma250: channel frame before the context memory is set up, channel", n, off);
    return 1;
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct dma250_model *m = model;

    if (width != 4u) {
        violation(m, "dma250: access that is not 32 bits wide, offset", off, width);
        return 0u;
    }
    if (off >= 0x1000u && off < 0x3000u)
        return frame_ok(m, (off - 0x1000u) >> 8, off & 0xFFu) ? channel_read(m, (off - 0x1000u) >> 8, off & 0xFFu) : 0u;
    switch (off) {
    case 0x200: return pending(m);
    case 0x208: return unit_status(m);
    case 0x20C: return m->ctrl;
    case 0x210: return m->cntxbase;
    case 0x214: return m->chptr;
    case 0x218: return m->chptr < m->nchan ? m->ch[m->chptr].chcfg : 0u;
    case 0x2F0: return m->statusptr;
    case 0x2F4: return m->statusptr == 0u ? enabled_map(m) : 0u;
    case 0xFB0: return m->bus_log2 << 16 | 31u << 10 | (m->nchan - 1u) << 4;
    case 0xFB4: return m->ntrig != 0u ? m->nchan << 9 | m->nchan * 2u : 0u;
    case 0xFB8: return 0x600u | (m->tz ? BIT(8) : 0u);
    case 0xFC8: return m->iidr;
    default:
        violation(m, "dma250: read of no register, offset", off, 0);
        return 0u;
    }
}

/* A write that must stay inside the fields of the register.
 * 레지스터 필드 범위 안에서만 써야 한다. */
static uint32_t fields(struct dma250_model *m, uint32_t v, uint32_t mask, uint32_t off)
{
    if ((v & ~mask) != 0u)
        violation(m, "dma250: reserved bits written 1, offset", off, v);
    return v & mask;
}

static void command(struct dma250_model *m, uint32_t n, uint32_t v)
{
    struct dma250_model_chan *c = &m->ch[n];
    uint32_t i;

    if ((v & ~(CMD_ENABLE | CMD_STOP)) != 0u)
        violation(m, "dma250: a command that is not modelled, channel", n, v);
    if ((v & CMD_ENABLE) != 0u) {
        if (c->enabled) {
            violation(m, "dma250: enable of an enabled channel", n, v);
            return;
        }
        enable(m, n);
        if (m->eager && (c->ctrl & (CTRL_SRCTRIG | CTRL_DSTTRIG)) == 0u && (c->autocfg & BIT(16)) == 0u)
            for (i = 0; i < 4u * 65536u && move(m, n); i++)
                ;
    } else if ((v & CMD_STOP) != 0u && c->enabled && !c->ending && !c->stopping) {
        c->stopping = 1;
        c->stop_ticks = 0u;
    }
}

static void channel_write(struct dma250_model *m, uint32_t n, uint32_t reg, uint32_t v)
{
    struct dma250_model_chan *c = &m->ch[n];

    if (reg == 0x00u) {
        command(m, n, v);
        return;
    }
    if (reg == 0x04u) {
        v = fields(m, v, STAT_FLAGS, reg);
        c->status &= ~(v | v >> 16);
        if ((v & STAT_ERR) != 0u)
            c->errinfo = 0u;
        return;
    }
    if (c->enabled) {
        violation(m, "dma250: write to a register that is locked while the channel is enabled, offset", reg, n);
        return;
    }
    switch (reg) {
    case 0x08: c->intren = fields(m, v, INTR_ALL, reg); break;
    case 0x0C:
        c->ctrl = fields(m, v, CTRL_MASK, reg);
        if ((v >> 27) != 0u || (v & BIT(24)) != 0u)
            violation(m, "dma250: GPO, trigger output or pause at the end: not modelled", v, n);
        break;
    case 0x10: c->src = v; break;
    case 0x18: c->dst = v; break;
    case 0x20:
        c->nsrc = v & 0xFFFFu;
        c->ndst = v >> 16;
        if (c->nsrc != c->ndst)
            violation(m, "dma250: the two halves of CH_XSIZE differ", v, n);
        break;
    /* a non-secure channel reads the non-secure attribute as 1, an unprivileged one the privileged attribute as 0
     * 비보안 채널은 비보안 속성을 1로 읽고 비특권 채널은 특권 속성을 0으로 읽는다. */
    case 0x28: c->srccfg = (fields(m, v, TRANSCFG_MASK, reg) | BIT(10)) & ~(c->chcfg & CHCFG_PRIV ? 0u : BIT(11)); break;
    case 0x2C: c->dstcfg = (fields(m, v, TRANSCFG_MASK, reg) | BIT(10)) & ~(c->chcfg & CHCFG_PRIV ? 0u : BIT(11)); break;
    case 0x30: c->inc = v; break;
    case 0x4C:
    case 0x50:
        if (m->ntrig == 0u)
            violation(m, "dma250: trigger register of a build without triggers", reg, n);
        *(reg == 0x4Cu ? &c->srctrig : &c->dsttrig) = fields(m, v, TRIG_MASK, reg);
        break;
    case 0x74:
        c->autocfg = fields(m, v, 0x1FFFFu, reg);
        if ((v & 0xFFFFu) != 0u)
            violation(m, "dma250: a finite number of restarts: not modelled", v, n);
        break;
    case 0x78:
        c->linkaddr = fields(m, v, 0xFFFFFFFDu, reg);
        if ((v & 1u) != 0u)
            violation(m, "dma250: a command link: not modelled", v, n);
        break;
    default: violation(m, "dma250: write to no register of a channel, offset", reg, n);
    }
}

static void write_cntxbase(struct dma250_model *m, uint32_t v)
{
    uint32_t n;

    if (enabled_map(m) != 0u)
        violation(m, "dma250: CNTXBASE written while channels are enabled", enabled_map(m), v);
    if (m->tied)
        violation(m, "dma250: CNTXBASE written, but the context memory is tied off", v, 0);
    m->cntxbase = v;
    m->context_writes++;
    m->context_dead = 0;
    m->init_pending = 1;                /* a master access is possible in a tick only / 마스터 접근은 틱 처리 중에만 가능하다. */
    for (n = 0; n < m->nchan; n++) {
        clear_registers(m, n);
        m->ch[n].valid = 1;
    }
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    struct dma250_model *m = model;
    uint32_t n = (off - 0x1000u) >> 8;

    if (width != 4u) {
        violation(m, "dma250: access that is not 32 bits wide, offset", off, width);
        return;
    }
    if (off >= 0x1000u && off < 0x3000u) {
        if (frame_ok(m, n, off & 0xFFu))
            channel_write(m, n, off & 0xFFu, v);
    } else {
        switch (off) {
        case 0x208:
            if ((v & (BIT(18) | BIT(19))) != 0u)
                violation(m, "dma250: STAT_ALLCHSTOPPED or STAT_ALLCHPAUSED written: it cancels a request", v, 0);
            m->status &= ~fields(m, v, 0x1E0000u, off);
            break;
        case 0x20C:
            m->ctrl = fields(m, v, UNIT_CTRL_MASK, off);
            if (v >> 30 == 3u)
                violation(m, "dma250: DISMINPWR has no value 3", v, 0);
            break;
        case 0x210: write_cntxbase(m, v); break;
        case 0x214: m->chptr = fields(m, v, 0x3Fu, off); break;
        case 0x218:
            if (m->chptr >= m->nchan || m->ch[m->chptr].enabled) {
                violation(m, "dma250: CHCFG of no channel, or of an enabled one", m->chptr, v);
                break;
            }
            if (!m->ch[m->chptr].valid)
                violation(m, "dma250: CHCFG before the context memory is set up, channel", m->chptr, v);
            v = fields(m, v, CHCFG_PRIV, off);
            if (v != m->ch[m->chptr].chcfg)
                clear_registers(m, m->chptr);
            m->ch[m->chptr].chcfg = v;
            break;
        case 0x2F0: m->statusptr = fields(m, v, 0xFu, off); break;
        default: violation(m, "dma250: write to no register, offset", off, v);
        }
    }
    update_irq(m);
}

/* ---- knobs ----
 * 테스트 제어 */
void dma250_model_budget(struct dma250_model *m, uint32_t units) { m->budget = units; }
void dma250_model_stop_delay(struct dma250_model *m, uint32_t ticks) { m->stop_delay = ticks; }
void dma250_model_eager(struct dma250_model *m, int on) { m->eager = on != 0; }
void dma250_model_done_early(struct dma250_model *m, int on) { m->done_early = on != 0; }
void dma250_model_single_only(struct dma250_model *m, int on) { m->single_only = on != 0; }
void dma250_model_cfgerr(struct dma250_model *m) { m->cfgerr = 1; }
void dma250_model_ctxerr(struct dma250_model *m, uint32_t n) { m->context_hit |= BIT(n); }
uint64_t dma250_model_progress(const struct dma250_model *m) { return m->progress; }

void dma250_model_poison(struct dma250_model *m, uint32_t n)
{
    struct dma250_model_chan *c = &m->ch[n];

    c->intren = 0x70Cu;
    c->ctrl = 0x067C05F3u;              /* both triggers, DONE at every round, everything reloaded, 8 bytes, priority 15
                                         * 양쪽 트리거 사용, 매 회차 DONE, 모든 값 다시 적재, 8바이트, 우선순위 15 */
    c->src = c->dst = 0x00000004u;
    c->nsrc = c->ndst = 0xFFFFu;
    c->srccfg = c->dstcfg = 0x000506FFu;
    c->inc = 0x80027FFFu;
    c->srctrig = c->dsttrig = 0x00FF0400u;
    c->autocfg = 0x0001FFFFu;
    c->linkaddr = 0xFFFFFFFDu;
}

void dma250_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct dma250_model *m = model;
    uint32_t n;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->irq_comb = cfg->irq[0];
    m->irq_chan = cfg->irq[1];
    m->nchan = cfg->param[0] - 1u < DMA250_MODEL_CHANNELS ? cfg->param[0] : DMA250_MODEL_CHANNELS;
    m->bus_log2 = cfg->param[1];
    m->ntrig = cfg->param[2];
    m->tz = cfg->param[3];
    m->req_first = cfg->param[4];
    m->tied = cfg->param[5];
    m->fifo = cfg->param[6] - 1u < DMA250_MODEL_FIFO ? cfg->param[6] : DMA250_MODEL_FIFO;
    m->iidr = DMA250_MODEL_IIDR;
    m->budget = ~0u;
    m->stop_delay = 1u;
    for (n = 0; n < m->nchan; n++) {
        clear_registers(m, n);
        m->ch[n].valid = m->tied != 0u;
    }
    if (cfg->param[7] != 0u) {          /* the boot command: it waits for a trigger that never comes
                                         * 부팅 명령은 끝내 오지 않는 트리거를 기다린다. */
        m->ch[0].valid = 1;
        m->ch[0].enabled = 1;
        m->ch[0].ctrl |= CTRL_SRCTRIG;
        m->ch[0].srctrig = 0xA00u;
        m->ch[0].nsrc = m->ch[0].ndst = 16u;
        m->ch[0].stopping = 0;
    }
}

const struct kw_sim_model_ops dma250_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc dma250_model_desc = {
    "dma250", sizeof(struct dma250_model), &dma250_model_ops, dma250_model_init
};

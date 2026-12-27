/* Behavioural model of the MODEL SPI controller for memory commands (xqspi_model.h). It depends only on kw_sim_model.h, the
 * register file and the description of the registers.
 * 메모리 명령용 가상 SPI 컨트롤러(xqspi_model.h)의 동작 모델이다. kw_sim_model.h와 레지스터 파일, 레지스터 설명에만 의존한다. */
#include <string.h>
#include <kw/reg.h>
#include "xqspi_model.h"

#define CTRL            0x00u
#define CTRL_EN             0x00000001u
#define CTRL_MODE3          0x00000002u
#define CTRL_DONEIE         0x00000010u
#define CTRL_ERRIE          0x00000020u
#define CTRL_CS             0x00000700u
#define CLKDIV          0x04u
#define CMD             0x08u
#define CMD_DIROUT          0x00004000u
#define CMD_ABORT           0x40000000u
#define CMD_GO              0x80000000u
#define CMD_FIELDS          0x001F7FFFu
#define ADDR            0x0Cu
#define LEN             0x10u
#define DATA            0x14u
#define STATUS          0x18u
#define STATUS_BUSY         0x00000001u
#define STATUS_DONE         0x00000002u
#define STATUS_ERR          0x00000004u
#define STATUS_RXNE         0x00000008u
#define STATUS_TXNF         0x00000010u
#define FIFOCFG         0x1Cu
#define FIFOCFG_DMAEN       0x00010000u
#define CAPS            0x20u

static const struct kw_regdef xqspi_defs[9] = {
    { .off = CTRL,    .width = 4, .rw = CTRL_EN | CTRL_MODE3 | CTRL_DONEIE | CTRL_ERRIE | CTRL_CS },
    { .off = CLKDIV,  .width = 4, .rw = 0xFFFFu },
    { .off = CMD,     .width = 4, .rw = CMD_FIELDS, .wo = CMD_ABORT | CMD_GO },
    { .off = ADDR,    .width = 4, .rw = 0xFFFFFFFFu },
    { .off = LEN,     .width = 4, .rw = 0xFFFFFFFFu },
    { .off = DATA,    .width = 4, .wo = 0xFFu },
    { .off = STATUS,  .width = 4, .w1c = STATUS_DONE | STATUS_ERR },
    { .off = FIFOCFG, .width = 4, .rw = 0x3Fu | FIFOCFG_DMAEN },
    { .off = CAPS,    .width = 4 },
};

static void bad(struct xqspi_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

static uint32_t reg(const struct xqspi_model *m, uint32_t off) { return kw_regfile_get(&m->regs, off); }
static uint32_t sck(const struct xqspi_model *m) { return m->clock_hz / 2u / (reg(m, CLKDIV) + 1u); }
static void note(struct xqspi_model *m, uint32_t v) { m->trace = (m->trace ^ v) * 16777619u; }
static uint32_t is_out(const struct xqspi_model *m) { return (reg(m, CMD) & CMD_DIROUT) != 0u; }

static void put(struct xqspi_model *m, uint8_t v) { m->fifo[(m->head + m->n++) % XQSPI_MODEL_FIFO] = v; }
static uint8_t take(struct xqspi_model *m)
{
    uint8_t v = m->fifo[m->head];

    m->head = (m->head + 1u) % XQSPI_MODEL_FIFO;
    m->n--;
    return v;
}

/* ---- the wire ----
 * 신호선 */
/* One clock: levels out on the lines of mask. Returns what the controller sees.
 * 한 클록 동안 mask로 지정한 라인에 레벨을 출력한다. 컨트롤러가 보는 값을 반환한다. */
static uint32_t clk(struct xqspi_model *m, uint32_t out, uint32_t mask)
{
    struct spi_slave *s = m->on;
    uint32_t lv = s != NULL && !m->lost ? s->clock(s, (out & mask) | (~mask & 15u), mask) : 15u;

    m->clocks++;
    note(m, mask << 8 | (out & mask) << 4 | lv);
    return lv;
}
/* Eight bits on 1 << sel lines, driven by the controller or by the chip; the byte that came in.
 * 컨트롤러나 칩이 구동하는 1 << sel개 라인에서 여덟 비트를 전송하고 들어온 바이트를 반환한다. */
static uint8_t wire(struct xqspi_model *m, uint32_t sel, int out, uint8_t v)
{
    uint32_t lines = 1u << sel, mask = (1u << lines) - 1u, i, lv, rx = 0u;

    for (i = 8u; i != 0u;) {
        i -= lines;
        /* On one line IO0 is always the controller's and IO1 the chip's.
         * 라인 하나를 쓸 때 IO0은 항상 컨트롤러가, IO1은 칩이 구동한다. */
        lv = clk(m, out ? (uint32_t)v >> i & mask : 1u, out || sel == 0u ? mask : 0u);
        rx |= (sel == 0u ? lv >> 1 & 1u : lv & mask) << i;
    }
    return (uint8_t)rx;
}

static void deselect(struct xqspi_model *m)
{
    note(m, 0x40000000u);
    if (m->on != NULL && !m->lost)
        m->on->select(m->on, 0, 0u, 0u);
    m->on = NULL;
    m->lost = 0;
}

static void finish(struct xqspi_model *m)                   /* the command is over, well or not
                                                             * 성공 여부와 관계없이 명령이 끝났다. */
{
    if (m->running)
        deselect(m);
    m->running = m->busy = m->header = 0;
    m->to_wire = m->to_push = 0u;
}
static void drop(struct xqspi_model *m)                     /* ABORT, EN = 0, and what an error does
                                                             * ABORT, EN = 0 또는 오류 발생 시 처리 */
{
    finish(m);
    m->n = 0u;
}

/* Puts the next data byte on the wire if the FIFO allows it; from: when the wire became free. With nothing left the command ends.
 * FIFO가 허용하면 다음 데이터 바이트를 신호선에 올린다. from은 신호선이 비게 된 시각이다. 남은 데이터가 없으면 명령이 끝난다. */
static void start(struct xqspi_model *m, uint64_t from)
{
    uint32_t sel = reg(m, CMD) >> 12 & 3u;

    if (!m->running || m->busy)
        return;
    if (m->to_wire == 0u) {
        finish(m);
        m->done = 1;
        return;
    }
    if (is_out(m) ? m->n == 0u : m->n == m->depth)
        return;                                             /* SCK pauses / SCK가 잠시 멈춘다. */
    m->busy = 1;
    m->to_wire--;
    m->bytes++;
    m->shift = is_out(m) ? (wire(m, sel, 1, take(m)), 0u) : wire(m, sel, 0, 0u);
    m->done_at = from + (8000000u >> sel) / sck(m);
}

/* Ends what is on the wire and whose time has come, at most `most` bytes.
 * 신호선에서 종료 시각에 도달한 전송을 최대 most바이트까지 완료한다. */
static void run(struct xqspi_model *m, uint32_t most)
{
    uint64_t now = m->env->now_us(m->env->host);

    while (most-- != 0u && m->busy && !m->stuck && !m->lost && now >= m->done_at) {
        m->busy = 0;
        if (!m->header && !is_out(m))
            put(m, m->shift);
        m->header = 0;
        start(m, m->done_at);
    }
}

/* CMD.GO: the select and everything before the data.
 * CMD.GO에서 칩 선택과 데이터 전까지의 모든 단계를 처리한다. */
static void go(struct xqspi_model *m, uint32_t cmd)
{
    uint32_t ctrl = reg(m, CTRL), alen = cmd >> 8 & 3u, asel = cmd >> 10 & 3u, dsel = cmd >> 12 & 3u, dummy = cmd >> 16 & 31u, i;
    uint64_t before = m->clocks;
    struct spi_slave *s = m->slave[(ctrl & CTRL_CS) >> 8];

    if ((ctrl & CTRL_EN) == 0u || (cmd & CMD_ABORT) != 0u)
        bad(m, "xqspi: GO without EN or together with ABORT", ctrl, cmd);
    if (alen == 3u || asel > 2u || dsel > 2u || 1u << asel > m->lines || 1u << dsel > m->lines)
        bad(m, "xqspi: address length or lines that there are not", cmd, m->lines);
    if (m->n != 0u || m->done || m->err)
        bad(m, "xqspi: GO with bytes in the FIFO, or with DONE or ERR of the last command", m->n, reg(m, STATUS));
    if ((m->closed >> ((ctrl & CTRL_CS) >> 8) & 1u) != 0u)
        bad(m, "xqspi: a chip select that is closed was asserted", (ctrl & CTRL_CS) >> 8, m->closed);
    m->n = 0u;
    m->running = 1;
    m->on = s;
    m->selects++;
    m->lost = m->lose != 0u && --m->lose == 0u;
    note(m, (ctrl & (CTRL_MODE3 | CTRL_CS)) | 0x80000000u);
    note(m, sck(m));
    if (s != NULL && !m->lost)
        s->select(s, 1, ctrl & CTRL_MODE3 ? 3u : 0u, sck(m));
    (void)wire(m, 0u, 1, (uint8_t)cmd);
    for (i = alen == 0u ? 0u : alen + 2u; i-- != 0u;)
        (void)wire(m, asel, 1, (uint8_t)(reg(m, ADDR) >> (8u * i)));
    for (i = 0; i < dummy; i++)
        (void)clk(m, 15u, i < 2u ? (1u << (1u << asel)) - 1u : 0u);
    m->to_wire = reg(m, LEN);
    m->to_push = (cmd & CMD_DIROUT) != 0u ? m->to_wire : 0u;
    m->busy = m->header = 1;
    m->done_at = m->env->now_us(m->env->host) + (m->clocks - before) * 1000000u / sck(m);
}

/* ---- what follows from the state: the status, the request line, the interrupt line ----
 * 현재 상태에 따라 상태 레지스터, 요청 라인, 인터럽트 라인 갱신 */
static void drive(struct xqspi_model *m)
{
    uint32_t ctrl = reg(m, CTRL), cfg = reg(m, FIFOCFG), thr = cfg & 0x3Fu, out = is_out(m), i;
    int live = m->regs.mode == KW_REGFILE_LIVE, dreq;

    dreq = live && (cfg & FIFOCFG_DMAEN) != 0u && m->served[out] < m->stop_after[out] &&
           (out ? m->running && m->to_push != 0u && m->depth - m->n >= thr : m->n >= thr);
    for (i = 0; i < 2u; i++)
        if (m->req[i] != 0u)
            m->env->req_set(m->env->host, m->req[i] - 1u, dreq);
    if (m->irq != 0u)
        m->env->irq_set(m->env->host, m->irq - 1u,
                        live && (((ctrl & CTRL_DONEIE) != 0u && m->done) || ((ctrl & CTRL_ERRIE) != 0u && m->err)));
}
static void update(struct xqspi_model *m)
{
    kw_regfile_set(&m->regs, STATUS, (m->running ? STATUS_BUSY : 0u) | (m->done ? STATUS_DONE : 0u) | (m->err ? STATUS_ERR : 0u) |
                   (m->n != 0u ? STATUS_RXNE : 0u) | (m->n < m->depth ? STATUS_TXNF : 0u) | m->n << 8);
    drive(m);
}

/* ---- registers ----
 * 레지스터 */
static uint32_t by_dma(const struct xqspi_model *m) { return reg(m, FIFOCFG) & FIFOCFG_DMAEN; }

/* An access to DATA that cannot be served, or that the test wants to fail.
 * 처리할 수 없거나 테스트가 실패시키려는 DATA 접근 */
static int refused(struct xqspi_model *m, int cannot)
{
    if (!(m->fail_at != 0u && --m->fail_at == 0u) && !cannot)
        return 0;
    drop(m);
    m->err = 1;
    m->errors++;
    return 1;
}
void xqspi_model_error(struct xqspi_model *m)
{
    (void)refused(m, 1);
    update(m);
}

static uint32_t on_read(struct kw_regfile *f, uint32_t off, uint32_t val)
{
    struct xqspi_model *m = f->owner;
    uint8_t v;

    if (off != DATA)
        return val;
    if (refused(m, m->n == 0u || is_out(m)))
        return 0xEEu;
    m->served[0] += by_dma(m) != 0u;
    v = take(m);
    start(m, m->env->now_us(m->env->host));                 /* there is room again / 다시 공간이 생겼다. */
    return v;
}

static void on_write(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t v)
{
    struct xqspi_model *m = f->owner;

    if (m->running && (off == CLKDIV || off == ADDR || off == LEN || (off == CMD && v != CMD_ABORT) ||
                       (off == CTRL && ((old ^ v) & ~(CTRL_DONEIE | CTRL_ERRIE)) != 0u && (v & CTRL_EN) != 0u)))
        bad(m, "xqspi: a register of the command written while it runs", off, v);
    if (off == CTRL && (v & CTRL_EN) == 0u) {
        drop(m);
    } else if (off == CLKDIV) {
        m->setups++;
    } else if (off == CMD) {
        if ((v & CMD_ABORT) != 0u) {
            m->aborts += m->running;
            drop(m);
        }
        if ((v & CMD_GO) != 0u)
            go(m, v);
    } else if (off == STATUS) {
        m->done = m->done && (v & STATUS_DONE) == 0u;
        m->err = m->err && (v & STATUS_ERR) == 0u;
    } else if (off == FIFOCFG) {
        if ((v & FIFOCFG_DMAEN) != 0u && ((v & 0x3Fu) == 0u || (v & 0x3Fu) > m->depth))
            bad(m, "xqspi: a request that never rises, or always", v, m->depth);
    } else if (off == DATA) {
        if (refused(m, m->n == m->depth || m->to_push == 0u))
            return;
        m->served[1] += by_dma(m) != 0u;
        m->to_push--;
        put(m, (uint8_t)v);
        start(m, m->env->now_us(m->env->host));
    }
}

/* ---- accesses and time ----
 * 접근과 시간 */
/* The CPU takes 32 bits of DATA, a DMA controller one byte.
 * CPU는 DATA에서 32비트를 가져가고 DMA 컨트롤러는 한 바이트를 가져간다. */
static uint32_t data_width(struct xqspi_model *m, uint32_t off, uint32_t width)
{
    if (off == DATA && width != 1u && by_dma(m) != 0u)
        bad(m, "xqspi: DATA used by the CPU while the DMA request is on", off, 0u);
    return off == DATA && width == 1u ? 4u : width;
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    struct xqspi_model *m = model;
    uint32_t v;

    if (m->regs.mode != KW_REGFILE_LIVE)
        return kw_regfile_read(&m->regs, off, width);
    if (by_dma(m) == 0u) {
        run(m, ~0u);
        update(m);
    }
    v = kw_regfile_read(&m->regs, off, data_width(m, off, width));
    update(m);
    return v;
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    struct xqspi_model *m = model;

    if (m->regs.mode != KW_REGFILE_LIVE)
        return;
    if (by_dma(m) == 0u)
        run(m, ~0u);
    kw_regfile_write(&m->regs, off, data_width(m, off, width), v);
    update(m);
}

static void tick(void *model)
{
    struct xqspi_model *m = model;

    if (m->regs.mode != KW_REGFILE_LIVE || by_dma(m) == 0u)
        return;
    run(m, m->depth / 2u);
    update(m);
}

static void fault(struct xqspi_model *m, uint8_t mode)
{
    if (m->running)
        deselect(m);                    /* the pin is pulled up on the board / 보드에서 이 핀을 풀업한다. */
    m->running = m->busy = 0;
    m->regs.mode = mode;
    drive(m);                           /* both lines fall; a frozen STATUS keeps its last value
                                         * 두 라인이 모두 내려간다. STATUS가 멈춘 상태이면 마지막 값을 유지한다. */
}
void xqspi_model_kill(void *model) { fault(model, KW_REGFILE_DEAD); }
void xqspi_model_freeze(void *model) { fault(model, KW_REGFILE_FROZEN); }

void xqspi_model_attach(struct xqspi_model *m, uint32_t cs, struct spi_slave *s) { m->slave[cs] = s; }

void xqspi_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct xqspi_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->clock_hz = cfg->param[0];
    m->lines = cfg->param[1] != 0u ? cfg->param[1] : 1u;
    m->depth = cfg->param[2] != 0u ? cfg->param[2] : 16u;
    m->irq = cfg->irq[0] != 0u ? cfg->irq[0] + 1u : 0u;
    m->req[0] = cfg->param[4];
    m->req[1] = cfg->param[5];
    m->stop_after[0] = m->stop_after[1] = ~0u;
    m->slave[0] = cfg->link[0];
    m->slave[1] = cfg->link[1];
    kw_regfile_init(&m->regs, xqspi_defs, 9, m->val, env, m);
    kw_regfile_set(&m->regs, CAPS, m->depth | (m->lines >= 4u ? 2u : m->lines >> 1) << 8);
    m->regs.on_read = on_read;
    m->regs.on_write = on_write;
    update(m);
}

const struct kw_sim_model_ops xqspi_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc xqspi_model_desc = { "xqspi", sizeof(struct xqspi_model), &xqspi_model_ops, xqspi_model_init };

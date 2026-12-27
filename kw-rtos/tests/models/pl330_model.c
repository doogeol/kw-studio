/* See pl330_model.h.
 * pl330_model.h를 참고한다. */
#include <string.h>
#include "pl330_model.h"

/* Registers.
 * 레지스터 */
enum {
    R_DSR = 0x000, R_DPC = 0x004, R_INTEN = 0x020, R_RIS = 0x024, R_INTMIS = 0x028, R_INTCLR = 0x02C, R_FSRD = 0x030,
    R_FSRC = 0x034, R_FTRD = 0x038, R_FTR = 0x040, R_CSR = 0x100, R_CHAN = 0x400, R_DBGSTATUS = 0xD00, R_DBGCMD = 0xD04,
    R_DBGINST0 = 0xD08, R_DBGINST1 = 0xD0C, R_CR0 = 0xE00, R_CRD = 0xE14, R_WD = 0xE80, R_ID = 0xFE0
};
#define MEMORY          0x80000000u     /* bus addresses from here on are memory, below are registers of peripherals
                                         * 이 버스 주소부터는 메모리이고 그 아래는 주변 장치 레지스터다. */
#define REQUEST_LEVELS  64u

static void violation(struct pl330_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

/* ---- interrupt lines --------------------------------------------------------------------------------
 * 인터럽트 라인 */
static int in_fault(uint32_t state) { return state == PL330M_FAULTING || state == PL330M_FAULTING_COMPLETING; }

static uint32_t fsrc(const struct pl330_model *m)
{
    uint32_t i, v = 0u;

    for (i = 0u; i < m->nchan; i++)
        v |= (uint32_t)in_fault(m->ch[i].state) << i;
    return v;
}

static void update_irq(struct pl330_model *m)
{
    uint32_t active = m->ris & m->inten, out = m->one_line ? active != 0u : active & m->irq_wired, changed, line;
    uint32_t aborted = fsrc(m) != 0u || m->mgr_state == PL330M_FAULTING;

    line = m->irq_abort - m->irq_event;
    if (m->irq_abort >= m->irq_event && line < 32u && (m->irq_wired >> line & 1u)) {
        out |= aborted << line;                                 /* irq_abort shares a line with an event
                                                                 * irq_abort가 이벤트와 라인을 공유한다. */
        aborted = 0u;
    }
    for (changed = out ^ m->out, line = 0u; changed != 0u; changed >>= 1, line++)
        if (changed & 1u)
            m->env->irq_set(m->env->host, m->irq_event + line, (int)(out >> line & 1u));
    m->out = out;
    if (aborted != m->out_abort && m->irq_abort != 0u)
        m->env->irq_set(m->env->host, m->irq_abort, (int)aborted);
    m->out_abort = aborted;
}

/* ---- the write queue --------------------------------------------------------------------------------
 * 쓰기 큐 */
/* Writes of thread n that have not reached the bus.
 * 아직 버스에 도달하지 않은 스레드 n의 쓰기 */
static uint32_t writes_of(const struct pl330_model *m, uint32_t n)
{
    uint32_t i, k = 0u;

    for (i = 0u; i < m->queued; i++)
        k += m->queue[i].chan == n;
    return k;
}

static void drop_writes(struct pl330_model *m, const struct pl330m_chan *c)
{
    uint32_t i, k = 0u;

    for (i = 0u; i < m->queued; i++) {
        if (m->queue[i].chan == (uint32_t)(c - m->ch))
            m->dropped++;
        else if (k++ != i)
            m->queue[k - 1u] = m->queue[i];
    }
    m->queued = k;
}

/* ---- threads ----------------------------------------------------------------------------------------
 * 스레드 */
static void stopped(struct pl330_model *m, struct pl330m_chan *c)
{
    c->state = PL330M_STOPPED;
    c->pc = 0u;                     /* invalid from now on; the address registers keep their values
                                     * 이제부터 유효하지 않지만 주소 레지스터는 값을 유지한다. */
    c->fill = 0u;
    memset(c->known, 0, sizeof c->known);
    m->progress++;
}

static void end_thread(struct pl330_model *m, struct pl330m_chan *c, uint32_t state, uint32_t delay)
{
    c->state = (uint8_t)state;
    c->fill = 0u;
    c->delay = delay;
    m->progress++;
    if (state == PL330M_KILLING)
        drop_writes(m, c);
    if (delay == 0u && writes_of(m, (uint32_t)(c - m->ch)) == 0u)
        stopped(m, c);
    else if (delay == 0u)
        c->delay = 1u;
}

static int fault(struct pl330_model *m, struct pl330m_chan *c, uint32_t type)
{
    c->state = PL330M_FAULTING_COMPLETING;
    c->ftr = type;
    c->fill = 0u;
    drop_writes(m, c);
    c->delay = 1u;
    m->progress++;
    return 1;
}

static void manager_fault(struct pl330_model *m, uint32_t type)
{
    m->mgr_state = PL330M_FAULTING;
    m->mgr_ftr = type;
}

static void raise_event(struct pl330_model *m, uint32_t e)
{
    uint32_t i, woken = 0u;

    m->ris |= 1u << e;
    if (m->inten >> e & 1u)
        return;
    for (i = 0u; i < m->nchan; i++)
        if (m->ch[i].state == PL330M_WAIT_EVENT && m->ch[i].wakeup == e) {
            m->ch[i].state = PL330M_EXECUTING;
            m->ch[i].pc += 2u;
            woken = 1u;
        }
    if (woken)
        m->ris &= ~(1u << e);       /* without a waiter it stays for the next DMAWFE
                                     * 기다리는 쪽이 없으면 다음 DMAWFE까지 남는다. */
}

/* ---- the debug interface: the only way in ------------------------------------------------------------
 * 유일한 진입 경로인 디버그 인터페이스 */
static void debug_go(struct pl330_model *m, uint32_t op, uint32_t arg)
{
    struct pl330m_chan *c = &m->ch[arg & 7u];

    if (m->mgr_state == PL330M_FAULTING)
        return;                     /* a faulting thread executes nothing but DMAKILL
                                     * 결함 상태인 스레드는 DMAKILL만 실행한다. */
    m->gos++;
    m->last_go = m->dbg0;
    if (arg >= m->nchan) {
        manager_fault(m, PL330M_F_OPERAND | PL330M_F_DEBUG);
    } else if ((m->cr0 >> 2 & 1u) != 0u && op == 0xA0u) {
        manager_fault(m, PL330M_F_GO | PL330M_F_DEBUG);
    } else if (c->state != PL330M_STOPPED) {
        violation(m, "pl330: DMAGO for a thread that is not Stopped, which ignores it", arg, c->state);
    } else {
        c->pc = c->prog = m->dbg1;
        c->ns = op == 0xA2u;
        c->state = PL330M_EXECUTING;
        c->fill = 0u;
        c->rt = PL330M_NONE;
        c->last = c->ends = 0u;
        memset(c->known, 0, sizeof c->known);
    }
}

void pl330_debug_take(struct pl330_model *m)
{
    uint32_t op = m->dbg0 >> 16 & 0xFFu, arg = m->dbg0 >> 24, n = m->dbg0 >> 8 & 7u;
    struct pl330m_chan *c = &m->ch[n];

    if (!m->dbg_busy)
        return;
    m->dbg_busy = 0u;
    m->progress++;
    if (op == 0x01u) {                                          /* DMAKILL / DMAKILL 명령 */
        m->kills++;
        m->last_kill = m->dbg0;
        if ((m->dbg0 & 1u) == 0u) {
            m->mgr_state = PL330M_STOPPED;
            m->mgr_ftr = m->keep_ftr ? m->mgr_ftr : 0u;
        } else if (n >= m->nchan) {
            violation(m, "pl330: DMAKILL for a channel that does not exist", n, m->nchan);
        } else if (c->state != PL330M_STOPPED) {
            c->ftr = m->keep_ftr ? c->ftr : 0u;
            if (m->erratum_784573 && c->state == PL330M_WAIT_PERIPH && c->wfp == 2u)
                m->iface[c->wakeup].deaf = 1u;
            end_thread(m, c, PL330M_KILLING, m->kill_delay);
        }
    } else if ((op == 0xA0u || op == 0xA2u) && (m->dbg0 & 1u) == 0u) {
        debug_go(m, op, arg);
    } else if (op == 0x34u && (arg >> 3) < m->nevents) {        /* DMASEV / DMASEV 명령 */
        raise_event(m, arg >> 3);
    } else {
        violation(m, "pl330: debug instruction that a thread refuses", m->dbg0, m->dbg1);
        if ((m->dbg0 & 1u) == 0u)
            manager_fault(m, PL330M_F_UNDEF | PL330M_F_DEBUG);
        else
            (void)fault(m, c, PL330M_F_UNDEF | PL330M_F_DEBUG);
    }
    update_irq(m);
}

/* ---- peripheral requests ----------------------------------------------------------------------------
 * 주변 장치 요청 */
/* What an interface does by itself: it answers a flush, or takes the next request if the last one is done with.
 * 인터페이스 자체에서 플러시에 응답하거나 이전 요청이 끝났으면 다음 요청을 받는다. */
static void take_request(struct pl330_model *m, uint32_t p)
{
    struct pl330m_if *i = &m->iface[p];
    uint32_t line = m->req_first + 2u * p;
    int burst, single;

    if (i->flush) {
        i->flush = m->no_flush_ack;
        m->progress += !i->flush;
        return;
    }
    if (i->req != PL330M_NONE || i->ack != PL330M_NONE || line + 1u >= REQUEST_LEVELS)
        return;
    burst = m->env->req_get(m->env->host, line);
    single = m->env->req_get(m->env->host, line + 1u);
    if (i->deaf && !burst)
        return;
    i->deaf = 0u;
    if (burst || (single && m->burst_only))
        i->req = PL330M_BURST;
    else if (single)
        i->req = PL330M_SINGLE;
}

/* Interface p for a thread: 0, or the thread faults.
 * 스레드가 쓸 인터페이스 p를 확인한다. 0이면 정상이고 아니면 스레드에 결함이 발생한다. */
static int interface_fault(struct pl330_model *m, struct pl330m_chan *c, uint32_t arg)
{
    uint32_t p = arg >> 3;

    if ((arg & 7u) != 0u || p >= m->nperiph)
        return fault(m, c, PL330M_F_OPERAND);
    if (c->ns && (m->cr4 >> p & 1u) == 0u)
        return fault(m, c, PL330M_F_PERIPH);
    return 0;
}

/* ---- loads and stores -------------------------------------------------------------------------------
 * 로드와 저장 */
static uint32_t src_beats(const struct pl330m_chan *c) { return (c->ccr >> 4 & 0xFu) + 1u; }
static uint32_t dst_beats(const struct pl330m_chan *c) { return (c->ccr >> 18 & 0xFu) + 1u; }

/* One beat. Memory of any width; a register of a peripheral 1, 2 or 4 bytes.
 * 전송 단위(beat) 하나다. 메모리는 어떤 폭도 가능하고 주변 장치 레지스터는 1, 2, 4바이트만 가능하다. */
static int beat(struct pl330_model *m, uint32_t addr, uint8_t *data, uint32_t size, int write)
{
    uint32_t i, v = 0u;

    if (addr >= MEMORY)
        return write ? m->env->mem_write(m->env->host, addr, data, size) : m->env->mem_read(m->env->host, addr, data, size);
    if (size > 4u) {
        violation(m, "pl330: a beat of more than 32 bits at a register", addr, size);
        return -1;
    }
    if (write) {
        for (i = 0u; i < size; i++)
            v |= (uint32_t)data[i] << (8u * i);
        return m->env->master_write(m->env->host, addr, size, v);
    }
    if (m->env->master_read(m->env->host, addr, size, &v) < 0)
        return -1;
    for (i = 0u; i < size; i++)
        data[i] = (uint8_t)(v >> (8u * i));
    return 0;
}

/* One AXI burst: an advancing one to memory is one access of the bus.
 * AXI 버스트 하나다. 메모리 주소가 증가하는 버스트는 버스 접근 한 번으로 처리한다. */
static int burst(struct pl330_model *m, uint32_t addr, uint8_t *data, uint32_t size, uint32_t beats, int inc, int write)
{
    uint32_t i;

    if ((addr & (size - 1u)) != 0u)
        violation(m, "pl330: an address that is not a multiple of the beat: not modelled", addr, size);
    if (inc && addr >= MEMORY)
        return beat(m, addr, data, size * beats, write);
    for (i = 0u; i < beats; i++)
        if (beat(m, addr + (inc ? i * size : 0u), data + i * size, size, write) < 0)
            return -1;
    return 0;
}

/* MFIFO lines that `bytes` bytes need which the channel will store at its destination address: a line has one bus word, and
 * the data lie in it as the destination wants them. For a fixed address they are split into the beats that will be stored
 * (manual, appendix B.4.1): each of them takes a line, however narrow it is.
 * 채널이 목적지 주소에 저장할 bytes바이트에 필요한 MFIFO 라인 수다. 각 라인에는 버스 워드 하나가 들어가며 목적지가 요구하는
 * 형태로 데이터가 배치된다. 고정 주소라면 저장할 beat 단위로 나눈다(설명서 부록 B.4.1). 폭이 아무리 좁아도 각 beat가 한 라인을
 * 차지한다. */
static uint32_t lines_for(const struct pl330_model *m, const struct pl330m_chan *c, uint32_t bytes)
{
    uint32_t size = 1u << (c->ccr >> 15 & 7u);

    if ((c->ccr >> 14 & 1u) == 0u && size < m->bus_bytes)
        return (bytes + size - 1u) / size;
    return bytes == 0u ? 0u : (bytes + (c->dar & (m->bus_bytes - 1u)) + m->bus_bytes - 1u) / m->bus_bytes;
}

/* The S and the B form run for their type of request only.
 * S 형식과 B 형식은 각자에 맞는 요청에만 실행된다. */
static int skipped(const struct pl330m_chan *c, uint32_t bs)
{
    return (bs == 1u && c->rt != PL330M_SINGLE) || (bs == 3u && c->rt != PL330M_BURST);
}

/* The acknowledge of a transfer: only the request that a DMAWFP has consumed is done with.
 * 전송 확인은 DMAWFP가 소비한 요청만 완료 처리한다. */
static void acknowledge(struct pl330_model *m, uint32_t port, uint32_t type)
{
    if (type != PL330M_NONE && m->iface[port].ack == type)
        m->iface[port].ack = PL330M_NONE;
}

/* DMALD, bs = 0, and the S and the B form, 1 and 3. 0: it cannot run now; 1: it has, or the thread has faulted.
 * DMALD는 bs = 0이고 S와 B 형식은 각각 1과 3이다. 반환값 0은 지금 실행할 수 없다는 뜻이고 1은 실행했거나 스레드에 결함이
 * 발생했다는 뜻이다. */
static int load(struct pl330_model *m, struct pl330m_chan *c, uint32_t bs)
{
    uint32_t size = 1u << (c->ccr >> 1 & 7u), beats = bs == 1u ? 1u : src_beats(c), bytes = beats * size;
    uint32_t i, lines, others = 0u;

    if (bs == 0u && m->budget < beats)
        return 0;                                               /* for the test it has not come so far yet
                                                                 * 테스트에서는 아직 이 지점까지 오지 않았다. */
    lines = lines_for(m, c, c->fill + bytes);
    if (lines > m->mfifo_lines || c->fill + bytes > sizeof c->fifo)
        return fault(m, c, PL330M_F_MFIFO);
    for (i = 0u; i < m->nchan; i++)
        if (&m->ch[i] != c)
            others += lines_for(m, &m->ch[i], m->ch[i].fill);
    if (others + lines > m->mfifo_lines)
        return 0;                                               /* waits for the stores of other channels
                                                                 * 다른 채널의 저장을 기다린다. */
    if (others + lines > m->max_lines)
        m->max_lines = others + lines;
    if (c->fill != 0u && !m->free_form)
        violation(m, "pl330: a second burst in the MFIFO: other channels may lack the lines", c->fill, bytes);
    if (burst(m, c->sar, c->fifo + c->fill, size, beats, (int)(c->ccr & 1u), 0) < 0)
        return fault(m, c, PL330M_F_READ);
    c->fill += bytes;
    if (c->ccr & 1u)
        c->sar += bytes;
    if (m->budget != PL330M_FOREVER)
        m->budget -= beats < m->budget ? beats : m->budget;
    m->loads++;
    return 1;
}

/* DMAST in its three forms; zero: DMASTZ; ack: the acknowledge that interface `port` gets when the write is complete. The
 * thread goes on as soon as the write is in the queue. 0: the queue is full.
 * 세 가지 DMAST 형식이다. zero는 DMASTZ이고 ack는 쓰기 완료 시 port 인터페이스가 받는 확인 응답이다. 쓰기가 큐에 들어가면
 * 스레드는 즉시 계속 진행한다. 0이면 큐가 가득 찼다. */
static int store(struct pl330_model *m, struct pl330m_chan *c, uint32_t bs, int zero, uint32_t ack, uint32_t port)
{
    uint32_t size = 1u << (c->ccr >> 15 & 7u), beats = bs == 1u ? 1u : dst_beats(c), bytes = beats * size;
    struct pl330m_write *w = &m->queue[m->queued];

    if (!zero && c->fill < bytes)
        return fault(m, c, PL330M_F_STORE);
    if (m->queued == m->queue_len)
        return 0;
    m->queued++;
    *w = (struct pl330m_write){ .addr = c->dar, .size = size, .beats = beats, .chan = (uint8_t)(c - m->ch),
                                .inc = c->ccr >> 14 & 1u, .ack = (uint8_t)ack, .port = (uint8_t)port };
    if (!zero) {
        memcpy(w->data, c->fifo, bytes);
        c->fill -= bytes;
        memmove(c->fifo, c->fifo + bytes, c->fill);
    }
    if (c->ccr >> 14 & 1u)
        c->dar += bytes;
    m->stores++;
    return 1;
}

/* The oldest writes reach the bus. An error stops their thread wherever it is by then: an imprecise abort.
 * 오래된 쓰기부터 버스에 도달한다. 오류가 나면 스레드가 그때 어디에 있든 정지시킨다. 비정밀 중단이다. */
static void drain(struct pl330_model *m, uint32_t n)
{
    struct pl330m_write w;

    for (; n != 0u && m->queued != 0u; n--) {
        w = m->queue[0];
        m->queued--;
        memmove(m->queue, m->queue + 1, m->queued * sizeof w);
        m->progress++;
        if (burst(m, w.addr, w.data, w.size, w.beats, w.inc, 1) < 0)
            (void)fault(m, &m->ch[w.chan], PL330M_F_WRITE);
        else
            acknowledge(m, w.port, w.ack);
    }
}

/* ---- the interpreter --------------------------------------------------------------------------------
 * 인터프리터 */
/* Copies `len` bytes at the program counter: from the instruction cache if they are there.
 * 프로그램 카운터 위치에서 len바이트를 복사한다. 명령어 캐시에 있으면 거기서 가져온다. */
static int fetch(struct pl330_model *m, struct pl330m_chan *c, uint8_t *to, uint32_t len)
{
    uint32_t i, at;

    for (i = 0u; i < len; i++) {
        at = c->pc + i - c->prog;
        if (at < PL330M_PROG_MAX && c->known[at]) {
            to[i] = c->code[at];
            continue;
        }
        if (m->env->mem_read(m->env->host, c->pc + i, &to[i], 1u) < 0)
            return -1;
        if (at < PL330M_PROG_MAX) {
            c->code[at] = to[i];
            c->known[at] = 1u;
        }
    }
    return 0;
}

/* The cache makes it a matter of luck which version of a rewritten program a thread runs. Its first byte may become a DMAEND
 * at any time: that is how a start is taken back which the thread may have seen already.
 * 캐시 때문에 다시 쓴 프로그램의 어느 버전을 스레드가 실행할지 알 수 없다. 첫 바이트는 언제든 DMAEND로 바뀔 수 있다. 이
 * 방식으로 스레드가 이미 봤을 수도 있는 시작 요청을 취소한다. */
static void check_unchanged(struct pl330_model *m, uint32_t n)
{
    struct pl330m_chan *c = &m->ch[n];
    uint8_t now[PL330M_PROG_MAX];
    uint32_t i, len = 0u;

    for (i = 0u; i < PL330M_PROG_MAX; i++)
        if (c->known[i])
            len = i + 1u;
    if (len == 0u || c->prog < MEMORY || m->env->mem_read(m->env->host, c->prog, now, len) < 0)
        return;
    for (i = 0u; i < len; i++)
        if (c->known[i] && now[i] != c->code[i] && (i != 0u || now[0] != 0u)) {
            violation(m, "pl330: a program that changes while its thread runs: channel, offset", n, i);
            memset(c->known, 0, sizeof c->known);
            return;
        }
}

static uint32_t length_of(uint32_t op)
{
    if (op == 0xBCu)
        return 6u;
    if (op == 0x54u || op == 0x56u || op == 0x5Cu || op == 0x5Eu)
        return 3u;
    if ((op >= 0x20u && op <= 0x3Fu) && op != 0x33u)
        return 2u;
    return 1u;
}

static int wait_for_peripheral(struct pl330_model *m, struct pl330m_chan *c, uint32_t op, uint32_t arg)
{
    struct pl330m_if *i = &m->iface[arg >> 3];
    uint32_t units = op == 0x32u ? src_beats(c) : 1u;

    m->progress += c->state != PL330M_WAIT_PERIPH;
    c->state = PL330M_WAIT_PERIPH;
    c->wakeup = (uint8_t)(arg >> 3);
    c->wfp = (uint8_t)(op & 3u);
    if (m->budget < units)
        return 0;                                               /* for the test the request has not come yet
                                                                 * 테스트에서는 아직 요청이 오지 않았다. */
    take_request(m, arg >> 3);
    if (op == 0x32u && i->req == PL330M_SINGLE) {               /* it drops single requests until a burst request comes
                                                                 * 버스트 요청이 올 때까지 단일 요청을 버린다. */
        i->req = PL330M_NONE;
        take_request(m, arg >> 3);
    }
    if (i->req == PL330M_NONE || (op == 0x32u && i->req == PL330M_SINGLE))
        return 0;
    if (op == 0x31u)
        c->rt = i->req;                                         /* a request that says "last" is not modelled
                                                                 * 마지막임을 표시하는 요청은 모델링하지 않는다. */
    else
        c->rt = op == 0x32u ? PL330M_BURST : PL330M_SINGLE;
    if (c->rt == i->req) {                                      /* a burst request satisfies DMAWFP single and stays
                                                                 * 버스트 요청은 DMAWFP single의 조건을 충족하고도 그대로
                                                                 * 남는다. */
        i->ack = i->req;
        i->req = PL330M_NONE;
    }
    c->state = PL330M_EXECUTING;
    return 1;
}

static int loop_end(struct pl330_model *m, struct pl330m_chan *c, uint32_t op, uint32_t back)
{
    uint8_t *lc = &c->lc[op >> 2 & 1u];

    if (op == 0x2Cu) {                                          /* DMALPFE: until the last request
                                                                 * DMALPFE는 마지막 요청까지 반복한다. */
        if (c->last)
            c->last = 0u;
        else
            c->pc -= back + 2u;
        return 1;
    }
    if (op != 0x38u && op != 0x39u && op != 0x3Bu && op != 0x3Cu && op != 0x3Du && op != 0x3Fu)
        return fault(m, c, PL330M_F_OPERAND);
    if (!skipped(c, op & 3u) && *lc != 0u) {
        (*lc)--;
        c->pc -= back + 2u;
    }
    return 1;
}

static int move(struct pl330_model *m, struct pl330m_chan *c, const uint8_t *b)
{
    uint32_t v = b[2] | (uint32_t)b[3] << 8 | (uint32_t)b[4] << 16 | (uint32_t)b[5] << 24;
    uint32_t src = v >> 1 & 7u, dst = v >> 15 & 7u;

    if (b[1] == 0u) {
        c->sar = v;
    } else if (b[1] == 2u) {
        c->dar = v;
    } else if (b[1] == 1u) {
        if (src > 4u || dst > 4u || (1u << src) > m->bus_bytes || (1u << dst) > m->bus_bytes)
            return fault(m, c, PL330M_F_OPERAND);
        if (c->ns && (v & 0x00800200u) != 0x00800200u)
            return fault(m, c, PL330M_F_RDWR);
        if (v >> 31 || (v & 0x3000u) == 0x2000u || (v & 0x0C000000u) == 0x08000000u)
            violation(m, "pl330: a CCR that the manual forbids", v, 0u);
        c->ccr = v;
    } else {
        return fault(m, c, PL330M_F_OPERAND);
    }
    return 1;
}

/* The shape of every program of this project: it begins with DMAMOV DAR, 0 (erratum 619517) and ends with DMAWMB, DMASEV of its
 * own channel, DMAEND; one that is only a DMAEND is a start that was taken back.
 * 이 프로젝트의 모든 프로그램은 DMAMOV DAR, 0으로 시작하고(정오표 619517) DMAWMB, 자기 채널의 DMASEV, DMAEND 순으로 끝난다.
 * DMAEND만 있는 프로그램은 취소된 시작 요청이다. */
static void check_shape(struct pl330_model *m, uint32_t n, const uint8_t *b)
{
    static const uint8_t first[6] = { 0xBC, 0x02, 0, 0, 0, 0 };
    struct pl330m_chan *c = &m->ch[n];

    if (c->pc == c->prog) {
        if (b[0] != 0u && memcmp(b, first, 6u) != 0)
            violation(m, "pl330: a program that does not begin with DMAMOV DAR, 0", n, b[0]);
    } else if (b[0] == 0u && c->ends != 2u) {
        violation(m, "pl330: a program that does not end with DMAWMB, DMASEV of its channel, DMAEND", n, c->pc - c->prog);
    }
    c->ends = b[0] == 0x13u ? 1u : b[0] == 0x34u && b[1] == n << 3 && c->ends == 1u ? 2u : 0u;
}

/* One instruction of thread n. 0: it has to wait.
 * 스레드 n의 명령어 하나다. 0이면 기다려야 한다. */
static int execute(struct pl330_model *m, uint32_t n)
{
    struct pl330m_chan *c = &m->ch[n];
    uint8_t b[6] = { 0 };
    uint32_t op, len, bs;
    int r = 1;

    if (c->state == PL330M_BARRIER) {
        if (writes_of(m, n) != 0u)
            return 0;
        c->state = PL330M_EXECUTING;                            /* the DMAWMB is complete / DMAWMB가 완료됐다. */
        c->pc++;
        m->progress++;
        return 1;
    }
    if (c->state != PL330M_EXECUTING && c->state != PL330M_WAIT_PERIPH)
        return 0;
    if (fetch(m, c, b, 1u) < 0)
        return fault(m, c, PL330M_F_FETCH);
    op = b[0];
    len = length_of(op);
    if (len > 1u && fetch(m, c, b, len) < 0)
        return fault(m, c, PL330M_F_FETCH);
    bs = op & 3u;
    if (!m->free_form && c->state == PL330M_EXECUTING)
        check_shape(m, n, b);
    switch (op) {
    case 0x00:                                                  /* DMAEND / 종료 명령 DMAEND */
        end_thread(m, c, PL330M_COMPLETING, m->end_delay);
        return 1;
    case 0x04: case 0x05: case 0x07:                            /* DMALD, DMALDS, DMALDB / DMALD, DMALDS, DMALDB 명령 */
        r = skipped(c, bs) ? 1 : load(m, c, bs);
        break;
    case 0x08: case 0x09: case 0x0B:                            /* DMAST, DMASTS, DMASTB / DMAST, DMASTS, DMASTB 명령 */
        r = skipped(c, bs) ? 1 : store(m, c, bs, 0, PL330M_NONE, 0u);
        break;
    case 0x0C:                                                  /* DMASTZ / DMASTZ 명령 */
        r = store(m, c, 0u, 1, PL330M_NONE, 0u);
        break;
    case 0x13:                                                  /* DMAWMB / DMAWMB 명령 */
        if (writes_of(m, n) == 0u)
            break;
        c->state = PL330M_BARRIER;
        m->progress++;
        return 0;
    case 0x12: case 0x18:                                       /* DMARMB, DMANOP: every read here is complete at once
                                                                 * DMARMB, DMANOP 명령이다. 여기서는 모든 읽기가 즉시 끝난다. */
        break;
    case 0x20: case 0x22:                                       /* DMALP / DMALP 명령 */
        c->lc[op >> 1 & 1u] = b[1];
        break;
    case 0x25: case 0x27: case 0x29: case 0x2B:                 /* DMALDPS, DMALDPB, DMASTPS, DMASTPB
                                                                 * DMALDPS, DMALDPB, DMASTPS, DMASTPB 명령 */
        if (interface_fault(m, c, b[1]))
            return 1;
        if (skipped(c, bs))
            break;
        if (op >= 0x28u) {
            r = store(m, c, bs, 0, bs == 3u ? PL330M_BURST : PL330M_SINGLE, b[1] >> 3);
            break;
        }
        r = load(m, c, bs);
        if (r && !in_fault(c->state))
            acknowledge(m, b[1] >> 3, bs == 3u ? PL330M_BURST : PL330M_SINGLE);
        break;
    case 0x30: case 0x31: case 0x32:                            /* DMAWFP / DMAWFP 명령 */
        if (interface_fault(m, c, b[1]))
            return 1;
        r = wait_for_peripheral(m, c, op, b[1]);
        break;
    case 0x34:                                                  /* DMASEV / DMASEV 명령 */
    case 0x36:                                                  /* DMAWFE / DMAWFE 명령 */
        if ((b[1] & (op == 0x34u ? 7u : 5u)) != 0u || (b[1] >> 3) >= m->nevents)
            return fault(m, c, PL330M_F_OPERAND);
        if (c->ns && (m->cr3 >> (b[1] >> 3) & 1u) == 0u)
            return fault(m, c, PL330M_F_EVENT);
        if (op == 0x34u) {
            raise_event(m, b[1] >> 3);
        } else {
            if (b[1] & 2u)
                memset(c->known, 0, sizeof c->known);
            if (((m->ris & ~m->inten) >> (b[1] >> 3) & 1u) == 0u) {
                c->state = PL330M_WAIT_EVENT;                   /* raise_event() goes on behind it
                                                                 * raise_event()가 그 뒤부터 계속 진행한다. */
                c->wakeup = b[1] >> 3;
                m->progress++;
                return 0;
            }
            m->ris &= ~(1u << (b[1] >> 3));
        }
        break;
    case 0x35:                                                  /* DMAFLUSHP / DMAFLUSHP 명령 */
        if (interface_fault(m, c, b[1]))
            return 1;
        m->iface[b[1] >> 3] = (struct pl330m_if){ PL330M_NONE, PL330M_NONE, 1u, m->iface[b[1] >> 3].deaf };
        m->flushes++;
        break;
    case 0x54: case 0x5C:                                       /* DMAADDH, DMAADNH / DMAADDH, DMAADNH 명령 */
        c->sar += (op == 0x5Cu ? 0xFFFF0000u : 0u) | b[1] | (uint32_t)b[2] << 8;
        break;
    case 0x56: case 0x5E:
        c->dar += (op == 0x5Eu ? 0xFFFF0000u : 0u) | b[1] | (uint32_t)b[2] << 8;
        break;
    case 0xBC:                                                  /* DMAMOV / DMAMOV 명령 */
        r = move(m, c, b);
        break;
    default:
        if (op < 0x28u || op > 0x3Fu)
            return fault(m, c, PL330M_F_UNDEF);
        r = loop_end(m, c, op, b[1]);                           /* DMALPEND; behind the DMASTP, whose bits look the same
                                                                 * DMASTP와 비트가 같아 보이므로 그 뒤에서 DMALPEND를 확인한다. */
    }
    if (r == 0)
        return 0;
    m->progress++;
    if (!in_fault(c->state))                                    /* a fault leaves the counter at its instruction
                                                                 * 결함이 나면 카운터는 해당 명령어 위치에 남는다. */
        c->pc += len;
    return 1;
}

static void delays(struct pl330_model *m)
{
    uint32_t i;

    for (i = 0u; i < m->nchan; i++) {
        struct pl330m_chan *c = &m->ch[i];

        if (c->state != PL330M_COMPLETING && c->state != PL330M_KILLING && c->state != PL330M_FAULTING_COMPLETING)
            continue;
        if (c->delay == PL330M_FOREVER || writes_of(m, i) != 0u)
            continue;                                           /* Completing waits for the writes
                                                                 * Completing 상태에서 쓰기를 기다린다. */
        m->progress++;
        if (--c->delay != 0u)
            continue;
        if (c->state == PL330M_FAULTING_COMPLETING)
            c->state = PL330M_FAULTING;
        else
            stopped(m, c);
    }
}

static void tick(void *model)
{
    struct pl330_model *m = model;
    uint32_t i, n;
    uint64_t before;

    drain(m, m->slow != 0u ? m->slow : PL330M_QUEUE);
    delays(m);
    for (i = 0u; i < m->nchan; i++)
        if (m->ch[i].state != PL330M_STOPPED)
            check_unchanged(m, i);
    if (!m->frozen) {
        for (i = 0u; i < m->nperiph; i++)
            take_request(m, i);
        for (i = 0u, before = ~0ull; i < m->step && m->progress != before; i++) {
            for (n = 0u, before = m->progress; n < m->nchan; n++)
                (void)execute(m, n);                            /* one instruction of each thread in turn
                                                                 * 각 스레드가 차례로 명령어 하나씩 실행한다. */
            if (m->slow == 0u)
                drain(m, PL330M_QUEUE);
        }
    }
    /* Behind the threads: a DMAGO that is taken in this tick moves nothing before the next one.
     * 스레드 처리 뒤에 실행한다. 이 틱에서 받아들인 DMAGO는 다음 틱 전까지 아무것도 옮기지 않는다. */
    if (m->dbg_busy && m->dbg_left != PL330M_FOREVER) {
        m->progress++;
        if (--m->dbg_left == 0u)
            pl330_debug_take(m);
    }
    update_irq(m);
}

/* ---- registers --------------------------------------------------------------------------------------
 * 레지스터 */
static uint32_t channel_status(const struct pl330m_chan *c)
{
    return c->state | (uint32_t)c->wakeup << 4 | (c->wfp == 2u ? 1u << 14 : 0u) | (c->wfp == 1u ? 1u << 15 : 0u) |
           (uint32_t)c->ns << 21;
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    static const uint8_t cell[4] = { 0x0D, 0xF0, 0x05, 0xB1 };
    struct pl330_model *m = model;
    uint32_t n;

    if (width != 4u) {
        violation(m, "pl330: access that is not 32 bits wide, offset", off, width);
        return 0u;
    }
    if (off >= R_FTR && off < R_FTR + 4u * m->nchan)
        return m->ch[(off - R_FTR) / 4u].ftr;
    if (off >= R_CSR && off < R_CSR + 8u * m->nchan) {
        n = (off - R_CSR) / 8u;
        return off % 8u == 0u ? channel_status(&m->ch[n]) : m->ch[n].pc;
    }
    if (off >= R_CHAN && off < R_CHAN + 0x20u * m->nchan && off % 0x20u <= 0x10u) {
        const struct pl330m_chan *c = &m->ch[(off - R_CHAN) / 0x20u];

        return off % 0x20u == 0x00u ? c->sar : off % 0x20u == 0x04u ? c->dar : off % 0x20u == 0x08u ? c->ccr :
               c->lc[off % 0x20u == 0x10u];
    }
    if (off >= R_ID && off < R_ID + 16u)
        return (0x00041330u | m->rev << 20) >> (2u * (off - R_ID)) & 0xFFu;
    if (off >= R_ID + 16u)
        return cell[(off - R_ID - 16u) / 4u];
    switch (off) {
    case R_DSR:         return m->mgr_state | (m->cr0 >> 2 & 1u) << 9;
    case R_DPC:         return 0u;
    case R_INTEN:       return m->inten;
    case R_RIS:         return m->ris;
    case R_INTMIS:      return m->ris & m->inten;
    case R_FSRD:        return m->mgr_state == PL330M_FAULTING;
    case R_FSRC:        return fsrc(m);
    case R_FTRD:        return m->mgr_ftr;
    case R_DBGSTATUS:   return m->dbg_busy;
    case R_CR0:         return m->cr0;
    case R_CR0 + 0x04:  return 0x74u;                           /* CR1: 8 cache lines of 16 bytes
                                                                 * CR1은 16바이트 캐시 라인 8개를 뜻한다. */
    case R_CR0 + 0x08:  return 0u;                              /* CR2: boot address / CR2는 부팅 주소다. */
    case R_CR0 + 0x0C:  return m->cr3 & (0xFFFFFFFFu >> (32u - m->nevents));
    case R_CR0 + 0x10:  return m->nperiph != 0u ? m->cr4 & (0xFFFFFFFFu >> (32u - m->nperiph)) : 0u;
    case R_CRD:         return m->crd;
    case R_WD:          return m->wd;
    default:
        violation(m, "pl330: read of a write-only register or of none, offset", off, 0u);
        return 0u;
    }
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    struct pl330_model *m = model;
    uint32_t events = 0xFFFFFFFFu >> (32u - m->nevents);

    if (width != 4u) {
        violation(m, "pl330: access that is not 32 bits wide, offset", off, width);
        return;
    }
    switch (off) {
    case R_INTEN:
        if ((v & ~events) != 0u)
            violation(m, "pl330: INTEN bit of an event that does not exist", v, m->nevents);
        m->inten = v & events;
        break;
    case R_INTCLR:
        if ((v & ~m->inten) != 0u)
            violation(m, "pl330: INTCLR for an event without its INTEN bit has no effect", v, m->inten);
        m->ris &= ~(v & m->inten);
        break;
    case R_DBGINST0:
    case R_DBGINST1:
    case R_DBGCMD:
        if (m->dbg_busy) {
            violation(m, "pl330: debug register written while an instruction is pending, offset", off, v);
        } else if (off == R_DBGINST0) {
            if ((v & 0xF8FEu) != 0u)
                violation(m, "pl330: reserved bits of DBGINST0", v, 0u);
            m->dbg0 = v;
        } else if (off == R_DBGINST1) {
            m->dbg1 = v;
        } else if (v != 0u) {
            violation(m, "pl330: reserved command in DBGCMD", v, 0u);
        } else {
            m->dbg_busy = 1u;
            m->dbg_left = m->dbg_delay;
            if (m->dbg_delay == 0u)
                pl330_debug_take(m);
        }
        break;
    case R_WD:
        if (m->rev == 0u)
            violation(m, "pl330: r0p0 has no watchdog register", off, v);
        m->wd = v & 1u;
        break;
    default:
        violation(m, "pl330: write to a read-only register or to none, offset", off, v);
    }
    update_irq(m);
}

/* ---- for tests --------------------------------------------------------------------------------------
 * 테스트용 */
void pl330_budget(struct pl330_model *m, uint32_t units)
{
    m->budget = units;
    m->frozen = units == 0u;
}

void pl330_stuck(struct pl330_model *m, int on)
{
    uint32_t i;

    m->kill_delay = on ? PL330M_FOREVER : 1u;
    for (i = 0u; i < m->nchan; i++)
        if (!on && m->ch[i].state == PL330M_KILLING)
            m->ch[i].delay = 1u;
}

/* The program of the thread is one that no memory holds any more: a DMAWFP whose request does not come.
 * 스레드의 프로그램은 더 이상 어떤 메모리에도 없다. 요청이 오지 않는 DMAWFP다. */
void pl330_preset_running(struct pl330_model *m, uint32_t n, uint32_t pc)
{
    struct pl330m_chan *c = &m->ch[n];

    c->pc = c->prog = pc;
    c->state = PL330M_WAIT_PERIPH;
    c->code[0] = 0x30u;
    c->code[1] = 0u;
    c->known[0] = c->known[1] = 1u;
    m->iface[0].ack = PL330M_BURST;
}

void pl330_preset_fault(struct pl330_model *m, uint32_t n, uint32_t ftr)
{
    m->ch[n].state = PL330M_FAULTING;
    m->ch[n].ftr = ftr;
    update_irq(m);
}

void pl330_preset_manager_fault(struct pl330_model *m)
{
    manager_fault(m, PL330M_F_FETCH);
    update_irq(m);
}

void pl330_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct pl330_model *m = model;
    uint32_t i, wired;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->irq_event = cfg->irq[0];
    m->irq_abort = cfg->irq[1];
    m->cr0 = cfg->param[0];
    m->crd = cfg->param[1];
    m->rev = cfg->param[2];
    m->req_first = cfg->param[3];
    m->nchan = (m->cr0 >> 4 & 7u) + 1u;
    m->nevents = (m->cr0 >> 17 & 0x1Fu) + 1u;
    m->nperiph = (m->cr0 & 1u) != 0u ? (m->cr0 >> 12 & 0x1Fu) + 1u : 0u;
    m->bus_bytes = 1u << (m->crd & 7u);
    m->mfifo_lines = (m->crd >> 20 & 0x3FFu) + 1u;
    m->queue_len = (m->crd >> 8 & 0xFu) + 1u;
    wired = cfg->param[4] != 0u ? cfg->param[4] : m->nevents;
    m->one_line = cfg->param[5];
    m->irq_wired = m->one_line ? 1u : 0xFFFFFFFFu >> (32u - wired);
    for (i = 0u; i < PL330M_CHANNELS; i++)
        m->ch[i].ccr = m->rev != 0u ? 0x00800200u : 0u;
    m->step = 64u;
    m->dbg_delay = cfg->param[6] ? 0u : 1u;
    m->end_delay = m->kill_delay = 1u;
    m->cr3 = m->cr4 = 0xFFFFFFFFu;
    m->budget = PL330M_FOREVER;
}

const struct kw_sim_model_ops pl330_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc pl330_model_desc = {
    "pl330", sizeof(struct pl330_model), &pl330_model_ops, pl330_model_init
};

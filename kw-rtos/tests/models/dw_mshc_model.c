/* Behavioural model of the DW MSHC: see dw_mshc_model.h. The numbers of the registers are written out here once more, so that
 * a mistake in the header of the driver is no mistake of the model.
 * DW MSHC 동작 모델이다. dw_mshc_model.h를 참고한다. 드라이버 헤더의 실수가 모델에 그대로 들어오지 않도록 레지스터 번호를
 * 여기에도 직접 적는다. */
#include <string.h>
#include "dw_mshc_model.h"

#define CTRL        0x00u
#define PWREN       0x04u
#define CLKDIV      0x08u
#define CLKSRC      0x0Cu
#define CLKENA      0x10u
#define TMOUT       0x14u
#define CTYPE       0x18u
#define BLKSIZ      0x1Cu
#define BYTCNT      0x20u
#define INTMASK     0x24u
#define CMDARG      0x28u
#define CMD         0x2Cu
#define RESP0       0x30u
#define MINTSTS     0x40u
#define RINTSTS     0x44u
#define STATUS      0x48u
#define FIFOTH      0x4Cu
#define VERID       0x6Cu
#define HCON        0x70u
#define RST_N       0x78u
#define BMOD        0x80u
#define DBADDR      0x88u
#define IDSTS       0x8Cu
#define IDINTEN     0x90u

#define CTRL_INT        0x00000010u
#define CTRL_IDMAC      0x02000000u
#define CMD_START       0x80000000u
#define CMD_CLOCK       0x00200000u
#define CMD_ABORT       0x00004000u
#define CMD_WAIT        0x00002000u
#define CMD_WRITE       0x00000400u
#define CMD_DATA        0x00000200u
#define CMD_CRC         0x00000100u
#define CMD_LONG        0x00000080u
#define CMD_RESP        0x00000040u
/* RINTSTS
 * RINTSTS 레지스터 */
#define RE      0x0002u
#define CD      0x0004u
#define DTO     0x0008u
#define TXDR    0x0010u
#define RXDR    0x0020u
#define RCRC    0x0040u
#define DCRC    0x0080u
#define RTO     0x0100u
#define DRTO    0x0200u
#define HTO     0x0400u
#define FRUN    0x0800u
#define HLE     0x1000u
#define SBE     0x2000u
#define EBE     0x8000u
#define DATA_FAULTS (DCRC | DRTO | FRUN | SBE | EBE)
/* IDSTS
 * IDSTS 레지스터 */
#define FBE     0x004u
#define DU      0x010u

static const struct kw_regdef defs[DW_MODEL_REGS] = {
    /* Bits 6 to 11 of CTRL belong to functions that are not modelled.
     * CTRL의 비트 6~11은 모델링하지 않은 기능에 쓰인다. */
    { .off = CTRL, .width = 4, .rw = CTRL_INT | 0x20u | CTRL_IDMAC, .wo = 7u },
    { .off = PWREN, .width = 4, .rw = 1u },
    { .off = CLKDIV, .width = 4, .rw = 0xFFu },
    { .off = CLKSRC, .width = 4, .rw = 3u },
    { .off = CLKENA, .width = 4, .rw = 0x00010001u },
    { .off = TMOUT, .width = 4, .reset = 0xFFFFFF40u, .rw = 0xFFFFFFFFu },
    { .off = CTYPE, .width = 4, .rw = 0x00010001u },
    { .off = BLKSIZ, .width = 4, .reset = 0x200u, .rw = 0xFFFFu },
    { .off = BYTCNT, .width = 4, .reset = 0x200u, .rw = 0xFFFFFFFFu },
    { .off = INTMASK, .width = 4, .rw = 0xFFFFFFFFu },
    { .off = CMDARG, .width = 4, .rw = 0xFFFFFFFFu },
    { .off = CMD, .width = 4, .reset = 0x20000000u, .rw = 0xA020E7FFu },    /* without boot, CE-ATA, stream, auto-stop
         * 부팅, CE-ATA, 스트림, 자동 정지 기능 제외 */
    { .off = RESP0, .width = 4 }, { .off = RESP0 + 4u, .width = 4 },
    { .off = RESP0 + 8u, .width = 4 }, { .off = RESP0 + 12u, .width = 4 },
    { .off = MINTSTS, .width = 4 },
    { .off = RINTSTS, .width = 4, .wo = 0xFFFFFFFFu },
    { .off = STATUS, .width = 4 },
    { .off = FIFOTH, .width = 4, .rw = 0x7FFF0FFFu },
    { .off = VERID, .width = 4 },
    { .off = HCON, .width = 4 },
    { .off = RST_N, .width = 4, .reset = 1u, .rw = 1u },
    { .off = BMOD, .width = 4, .rw = 0xFEu, .wo = 1u, .ign = 0x700u },
    { .off = DBADDR, .width = 4, .rw = 0xFFFFFFFCu },
    { .off = IDSTS, .width = 4, .wo = 0x337u, .ign = 0x1FC00u },
    { .off = IDINTEN, .width = 4, .rw = 0x337u },
};

static uint32_t reg(const struct dw_mshc_model *m, uint32_t off) { return kw_regfile_get(&m->regs, off); }
static uint64_t now(const struct dw_mshc_model *m) { return m->env->now_us(m->env->host); }
static void bad(const struct dw_mshc_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

uint32_t dw_mshc_model_hz(const struct dw_mshc_model *m)
{
    return (m->sh_ena & 1u) == 0u ? 0u : m->sh_div != 0u ? m->cclk_in / (2u * m->sh_div) : m->cclk_in;
}

static uint32_t width(const struct dw_mshc_model *m)
{
    uint32_t t = reg(m, CTYPE);

    return (t & 0x10000u) != 0u ? 8u : (t & 1u) != 0u ? 4u : 1u;
}

/* The controller has no setting for the timing of the bus: with the hold register it drives in a way that serves both
 * timings of a device, so the device always finds what it was switched to.
 * 컨트롤러에는 버스 타이밍 설정이 없다. 홀드 레지스터로 장치의 두 가지 타이밍에 모두 맞게 구동하므로 장치가 어느 타이밍으로
 * 전환해도 일치한다. */
static uint8_t device_timing(const struct dw_mshc_model *m) { return (emmc_card_ext_csd(m->card)[185] & 15u) == 1u; }
static void drive_bus(struct dw_mshc_model *m)
{
    emmc_card_bus(m->card, dw_mshc_model_hz(m), (uint8_t)width(m), device_timing(m));
}

/* Data time-out in microseconds: TMOUT[31:8] card clocks.
 * TMOUT[31:8] 카드 클록을 마이크로초로 환산한 데이터 타임아웃 */
static uint64_t data_limit(const struct dw_mshc_model *m)
{
    uint32_t hz = dw_mshc_model_hz(m);

    return hz == 0u ? ~0ull : (uint64_t)(reg(m, TMOUT) >> 8) * 1000000u / hz + 1u;
}

/* ---- the lines ----------------------------------------------------------------------------------------------------------
 * 신호 라인 */
/* Causes that follow the level of the FIFO, then the interrupt output.
 * FIFO 레벨에 따라 달라지는 원인을 반영한 뒤 인터럽트를 출력한다. */
static void levels(struct dw_mshc_model *m)
{
    uint32_t th = reg(m, FIFOTH);

    if (m->data == 1u && !m->dma && m->count > (th >> 16 & 0xFFFu))
        m->rint |= RXDR;
    if (m->data == 2u && !m->dma && m->count <= (th & 0xFFFu) &&
        ((m->options & DW_MODEL_TXDR_NEEDED) == 0u || m->host_words != 0u))
        m->rint |= TXDR;
    m->env->irq_set(m->env->host, m->irq, ((reg(m, CTRL) & CTRL_INT) != 0u && (m->rint & reg(m, INTMASK)) != 0u) ||
                                          (m->idsts & 0x300u) != 0u);
}

/* ---- the data path --------------------------------------------------------------------------------------------------------
 * 데이터 경로 */
/* Every byte is through on the side of the card. A read is over for the data path only when its words have left the FIFO.
 * 카드 쪽에서 모든 바이트가 통과했다. 읽기는 해당 워드가 모두 FIFO에서 나가야 데이터 경로에서 끝난다. */
static void data_over(struct dw_mshc_model *m)
{
    m->rint |= DTO;
    m->bytes_left = 0;
    if (m->data == 2u || m->dma || m->count == 0u)
        m->data = 0;
}

/* An error that ends the transfer at once.
 * 전송을 즉시 끝내는 오류 */
static void data_abort(struct dw_mshc_model *m, uint32_t bits)
{
    m->rint |= bits;
    m->data = 3;
    m->torn |= m->dma;
    if ((m->options & DW_MODEL_DTO_ON_ERROR) != 0u) {
        m->rint |= DTO;
        m->data = 0;
    }
}

static void next_block(struct dw_mshc_model *m)
{
    m->block_no++;
    m->fill = 0;
    m->fetched = m->sending = 0;
    m->bytes_left -= 512u;
    m->block_at = now(m) + m->block_us;
    if (m->bytes_left != 0u)
        return;
    if (m->crc_bad && (m->options & DW_MODEL_DTO_ON_ERROR) == 0u)
        m->data = 3;                    /* the data has passed, but nothing says so
                                         * 데이터가 통과했지만 이를 알리는 표시가 없다. */
    else
        data_over(m);
}

/* The DMA has stopped for good. RINTSTS does not say so: the FIFO fills up, or stays empty, and HTO comes in the end.
 * DMA가 완전히 멈췄지만 RINTSTS에는 표시되지 않는다. FIFO가 가득 차거나 빈 채로 남다가 결국 HTO가 발생한다. */
static void dma_dead(struct dw_mshc_model *m, uint32_t bit)
{
    m->idsts |= bit;
    m->data = 4;
    m->stalled = 0;
    m->torn = 1;
    m->halted |= bit == FBE;
    if (bit == FBE && (m->options & DW_MODEL_FBE_IDLE) != 0u && (m->cmd & CMD_WRITE) == 0u && m->bytes_left == 512u &&
        m->fifo_depth >= 128u)
        m->data = 0;
}

/* Descriptor under m->desc. 0: the DMA has stopped.
 * m->desc가 가리키는 디스크립터다. 0이면 DMA가 멈췄다. */
static int fetch(struct dw_mshc_model *m)
{
    if (m->fault.fbe != 0u || m->env->mem_read(m->env->host, m->desc, m->des, sizeof m->des) != 0) {
        m->fault.fbe = 0;
        dma_dead(m, FBE);
        return 0;
    }
    if (m->fault.no_own != 0u) {
        m->fault.no_own = 0;
        m->des[0] &= ~CMD_START;
    }
    if ((m->des[0] & CMD_START) == 0u) {        /* OWN is the same bit / OWN은 같은 비트다. */
        dma_dead(m, DU);
        return 0;
    }
    if (m->ndesc < 16u) {
        m->des0[m->ndesc] = m->des[0];
        m->des1[m->ndesc] = m->des[1];
    }
    if (((m->des[0] & 8u) != 0u) != (m->ndesc == 0u))
        bad(m, "dw_mshc: FS is not on the first descriptor, or on a later one", m->des[0], m->ndesc);
    m->ndesc++;
    m->buf = m->des[2];
    m->buf_left = m->des[1] & 0x1FFFu;
    if (m->buf_left == 0u || (m->buf_left & 3u) != 0u || (m->des[1] >> 13) != 0u || ((m->buf | m->desc | m->des[3]) & 3u) != 0u)
        bad(m, "dw_mshc: descriptor with a bad size or address", m->des[1], m->buf);
    return 1;
}

/* Moves one block between m->block and the memory. 0: the DMA has stopped.
 * m->block과 메모리 사이에서 블록 하나를 옮긴다. 0이면 DMA가 멈췄다. */
static int dma_block(struct dw_mshc_model *m, int to_memory)
{
    uint32_t done = 0, n;
    int r;

    while (done < 512u) {
        if (m->buf_left == 0u && !fetch(m))
            return 0;
        n = m->buf_left < 512u - done ? m->buf_left : 512u - done;
        r = to_memory ? m->env->mem_write(m->env->host, m->buf, m->block + done, n)
                      : m->env->mem_read(m->env->host, m->buf, m->block + done, n);
        if (r != 0) {
            dma_dead(m, FBE);
            return 0;
        }
        done += n;
        m->buf += n;
        m->buf_left -= n;
        if (m->buf_left != 0u)
            continue;
        m->des[0] &= ~CMD_START;
        (void)m->env->mem_write(m->env->host, m->desc, m->des, 4);
        if (((m->des[0] & 4u) != 0u) != (m->bytes_left == 512u && done == 512u))
            bad(m, "dw_mshc: LD does not mark the end of BYTCNT", m->des[0], m->bytes_left);
        m->desc = (m->des[0] & 0x10u) != 0u ? m->des[3] : m->desc + 16u;
    }
    if (m->bytes_left == 512u && m->buf_left != 0u)
        bad(m, "dw_mshc: a descriptor is longer than BYTCNT", m->des[1], m->buf_left);
    m->dma_blocks++;
    return 1;
}

static uint32_t word_of(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* A FIFO that is full during a read or empty during a write stops the card clock. Nothing is lost.
 * 읽는 중 FIFO가 가득 차거나 쓰는 중 비면 카드 클록이 멈춘다. 데이터 손실은 없다. */
static void stall(struct dw_mshc_model *m, int is)
{
    if (!is) {
        m->stalled = 0;
        return;
    }
    if (m->stalled == 0u) {
        m->stalled = 1;
        m->stall_at = now(m);
        m->clock_stops++;
    }
    if (m->stalled == 1u && now(m) - m->stall_at >= data_limit(m)) {
        m->stalled = 2;
        m->rint |= HTO;
        m->htos++;
    }
}

/* The fault of this block, if it is its turn. 1: the block is not moved.
 * 이 블록 차례이면 결함을 적용한다. 1이면 블록을 옮기지 않는다. */
static int block_fault(struct dw_mshc_model *m)
{
    uint32_t bits = m->fault.rint & DATA_FAULTS;

    if (bits == 0u || m->block_no != m->fault.rint_block)
        return 0;
    m->fault.rint = 0;
    if (bits == DCRC) {
        m->rint |= DCRC;                /* the transfer goes on / 전송은 계속된다. */
        m->crc_bad = 1;
        return 0;
    }
    data_abort(m, bits);
    return 1;
}

static void run_read(struct dw_mshc_model *m)
{
    uint32_t n;
    int r;

    if (!m->fetched) {
        if (m->bytes_left == 0u)
            return;
        if (now(m) < m->block_at) {
            if (now(m) + m->block_us - m->block_at >= data_limit(m))
                data_abort(m, DRTO);
            return;
        }
        if (m->fault.no_start != 0u) {
            m->fault.no_start = 0;
            m->data = 3;
            return;
        }
        if (block_fault(m))
            return;
        r = emmc_card_read_block(m->card, m->block, now(m));
        if (r == 0) {
            if (now(m) - m->block_at >= data_limit(m))
                data_abort(m, DRTO);
            return;
        }
        if (r < 0) {
            m->rint |= DCRC;
            m->crc_bad = 1;
        }
        m->fetched = 1;
    }
    if (m->dma) {
        if (dma_block(m, 1))
            next_block(m);
        return;
    }
    for (n = m->fill; m->fill < 128u && m->count < m->fifo_depth; m->fill++)
        m->fifo[(m->head + m->count++) % m->fifo_depth] = word_of(&m->block[4u * m->fill]);
    stall(m, m->fill == n);
    if (m->fill == 128u)
        next_block(m);
}

static void run_write(struct dw_mshc_model *m)
{
    uint32_t w, i, n;
    int r;

    if (!m->sending) {                  /* a block starts when the device has let go of DAT0
                                         * 장치가 DAT0을 놓으면 블록을 시작한다. */
        if (now(m) < m->block_at || emmc_card_dat0_low(m->card, now(m)))
            return;
        if (block_fault(m))
            return;
        m->sending = 1;
    }
    if (m->dma) {
        if (!dma_block(m, 0))
            return;
    } else {
        for (n = m->fill; m->fill < 128u && m->count != 0u; m->fill++) {
            w = m->fifo[m->head];
            m->head = (m->head + 1u) % m->fifo_depth;
            m->count--;
            for (i = 0; i < 4u; i++)
                m->block[4u * m->fill + i] = (uint8_t)(w >> (8u * i));
        }
        stall(m, m->fill == n);
        if (m->fill < 128u)
            return;
    }
    r = emmc_card_write_block(m->card, m->block, now(m));
    if (r == 0) {
        data_abort(m, EBE);
        return;
    }
    if (r == 5) {
        m->rint |= DCRC;
        m->crc_bad = 1;
    }
    next_block(m);
}

static void start_data(struct dw_mshc_model *m)
{
    uint32_t th = reg(m, FIFOTH), burst = (th >> 28 & 7u) == 0u ? 1u : 2u << (th >> 28 & 7u);

    m->data = (m->cmd & CMD_WRITE) != 0u ? 2u : 1u;
    m->bytes_left = reg(m, BYTCNT);
    if (reg(m, BLKSIZ) != 512u || m->bytes_left == 0u || m->bytes_left % 512u != 0u)
        bad(m, "dw_mshc: a data command with BLKSIZ, BYTCNT other than whole blocks of 512", reg(m, BLKSIZ), m->bytes_left);
    m->host_words = m->bytes_left / 4u;
    m->block_no = m->fill = 0;
    m->fetched = m->sending = m->stalled = m->crc_bad = 0;
    m->block_at = now(m) + m->block_us;
    m->dma = (reg(m, CTRL) & CTRL_IDMAC) != 0u;
    if (m->count != 0u && !m->dma)
        bad(m, "dw_mshc: words of an earlier transfer are in the FIFO", m->count, m->cmd);
    if (!m->dma)
        return;
    if ((reg(m, BMOD) & 0x80u) == 0u || (m->options & DW_MODEL_IDMAC64) != 0u)
        bad(m, "dw_mshc: internal DMA without BMOD.DE, or with 32-bit descriptors where they have 64 bits", reg(m, BMOD), 0);
    if (((th >> 16 & 0xFFFu) + 1u) % burst != 0u || (m->fifo_depth - (th & 0xFFFu)) % burst != 0u)
        m->rint |= FRUN;                /* the burst does not divide the watermarks
                                         * 워터마크가 버스트 크기로 나누어떨어지지 않는다. */
    m->head = m->count = 0;             /* the first descriptor resets the FIFO / 첫 디스크립터가 FIFO를 리셋한다. */
    if (m->torn)
        bad(m, "dw_mshc: internal DMA started without BMOD.SWR behind a transfer that was broken off", m->cmd, 0);
    m->desc = reg(m, DBADDR);
    m->buf_left = 0;
    m->ndesc = 0;
    if (m->halted)
        m->data = 4;
}

/* ---- commands ---------------------------------------------------------------------------------------------------------------
 * 명령 */
static void send(struct dw_mshc_model *m)
{
    uint32_t cw = reg(m, CMD), index = cw & 63u, wrong = m->fault.rint & (RE | RCRC | RTO);
    int kind, crc_ok = 1;

    m->cmd = cw;
    m->early = m->late = 0;
    m->running = 1;
    m->cmd_at = now(m) + m->cmd_us;
    if (m->ncmds < DW_MODEL_LOG)
        m->cmds[m->ncmds] = cw;
    m->ncmds++;
    m->fault.rint &= ~wrong;
    if (now(m) - m->rst_high_at < 200u && m->rst_high_at != 0u)
        bad(m, "dw_mshc: a command within 200 us of RST_n", cw, 0);
    if ((cw & CMD_ABORT) != 0u && m->data != 0u) {
        m->data = 0;
        m->rint |= DTO;
    }
    if (dw_mshc_model_hz(m) == 0u) {
        bad(m, "dw_mshc: a command while the card clock is off", cw, 0);
        m->early = (cw & CMD_RESP) != 0u ? RTO : 0u;
        return;
    }
    if ((reg(m, PWREN) & 1u) == 0u) {   /* the device has no supply / 장치에 전원이 공급되지 않는다. */
        m->early = (cw & CMD_RESP) != 0u ? RTO : 0u;
        return;
    }
    if (device_timing(m) != m->card->hs)
        drive_bus(m);
    if (wrong == RTO)
        m->card->fault.silent_cmd = 0;  /* damaged on the way: the device does not answer
                                         * 전달 중에 손상돼 장치가 응답하지 않는다. */
    kind = emmc_card_cmd(m->card, (uint8_t)index, reg(m, CMDARG), m->resp, &crc_ok, now(m));
    if ((cw & CMD_RESP) == 0u)
        return;
    if (kind == EMMC_RSP_NONE) {
        m->early = RTO;
        return;
    }
    if ((kind == EMMC_RSP_136) != ((cw & CMD_LONG) != 0u))
        m->early |= RE;
    if ((cw & CMD_CRC) != 0u && !crc_ok)
        m->early |= RCRC;
    m->early |= wrong & ~RTO;
    m->late = CMD_START;                /* there is a response to store / 저장할 응답이 있다. */
}

/* The end of a command, in two steps: the error bit of its response, then Command Done [A].
 * 명령은 두 단계로 끝난다. 먼저 응답의 오류 비트가 보이고 이어서 Command Done이 온다 [A]. */
static void command_step(struct dw_mshc_model *m)
{
    if (m->running == 1u) {
        m->rint |= m->early;
        m->running = 2;
        if (m->early != 0u && (m->options & DW_MODEL_RESP_LATE_OFF) == 0u) {
            m->cmd_at = now(m) + 2u;
            return;
        }
    }
    m->running = 0;
    m->rint |= CD;
    if (m->late != 0u) {
        kw_regfile_set(&m->regs, RESP0, m->resp[0]);
        if ((m->cmd & CMD_LONG) != 0u) {
            kw_regfile_set(&m->regs, RESP0 + 4u, m->resp[1]);
            kw_regfile_set(&m->regs, RESP0 + 8u, m->resp[2]);
            kw_regfile_set(&m->regs, RESP0 + 12u, m->resp[3]);
        }
    }
    /* The data phase follows an error of the response, but not a response that never came.
     * 응답에 오류가 있어도 데이터 단계가 이어지지만 응답이 아예 없으면 이어지지 않는다. */
    if ((m->cmd & CMD_DATA) != 0u && (m->early & RTO) == 0u && m->late != 0u)
        start_data(m);
}

static int drop(uint32_t *after, uint32_t *n)
{
    if (*n == 0u)
        return 0;
    if (*after != 0u) {
        (*after)--;
        return 0;
    }
    (*n)--;
    return 1;
}

static void take(struct dw_mshc_model *m)
{
    uint32_t cw = reg(m, CMD);
    int clock = (cw & CMD_CLOCK) != 0u;

    if (m->fault.stuck != 0u) {
        m->fault.stuck--;
        m->pending = 0;
        m->stuck = 1;
        return;
    }
    if (clock ? drop(&m->fault.clk_drop_after, &m->fault.clk_drops) : drop(&m->fault.drop_after, &m->fault.drops)) {
        m->rint |= HLE;
        m->pending = 0;
        m->sticky = (m->options & DW_MODEL_HLE_STICKY) != 0u;
        return;
    }
    /* Held back: behind the running command, and with wait_prvdata_complete behind the data.
     * 실행 중인 명령 뒤에서 대기한다. wait_prvdata_complete가 있으면 데이터가 끝날 때까지도 기다린다. */
    if (m->running != 0u || ((cw & CMD_WAIT) != 0u && m->data != 0u) ||
        (clock && (cw & CMD_WAIT) != 0u && emmc_card_dat0_low(m->card, now(m))))
        return;
    m->pending = 0;
    if (!clock) {
        send(m);
        return;
    }
    if (reg(m, CLKDIV) != m->sh_div && (m->sh_ena & 1u) != 0u)
        bad(m, "dw_mshc: the divider changes while the card clock runs", m->sh_div, reg(m, CLKDIV));
    if (reg(m, CLKSRC) != 0u)
        bad(m, "dw_mshc: CLKSRC names a divider that does not exist", reg(m, CLKSRC), 0);
    m->sh_div = reg(m, CLKDIV);
    m->sh_ena = reg(m, CLKENA);
    m->clk_cmds++;
    drive_bus(m);
}

/* ---- time ---------------------------------------------------------------------------------------------------------------------
 * 시간 */
/* Everything that is due. The data path moves one portion per microsecond, and only from tick() where it masters the bus.
 * 처리할 시점이 된 작업을 모두 실행한다. 데이터 경로는 버스 마스터로 동작하는 tick() 안에서만 마이크로초당 한 부분씩 옮긴다. */
static void run(struct dw_mshc_model *m)
{
    uint64_t t = now(m);

    if (m->pending && t >= m->take_at)
        take(m);
    if (m->running != 0u && t >= m->cmd_at)
        command_step(m);
    if ((m->data == 1u || m->data == 2u) && t != m->moved_at && (!m->dma || m->ticking)) {
        m->moved_at = t;
        if (m->data == 1u)
            run_read(m);
        else
            run_write(m);
    }
    if (m->data == 4u)
        stall(m, 1);
    levels(m);
}

static void tick(void *model)
{
    struct dw_mshc_model *m = model;

    m->ticking = 1;
    run(m);
    m->ticking = 0;
}

/* ---- registers ------------------------------------------------------------------------------------------------------------------
 * 레지스터 */
static uint32_t status(const struct dw_mshc_model *m)
{
    uint32_t th = reg(m, FIFOTH);

    return (m->count > (th >> 16 & 0xFFFu)) | (uint32_t)(m->count <= (th & 0xFFFu)) << 1 | (uint32_t)(m->count == 0u) << 2 |
           (uint32_t)(m->count == m->fifo_depth) << 3 | (m->running != 0u ? 7u << 4 : 0u) | 1u << 8 |
           (uint32_t)emmc_card_dat0_low(m->card, now(m)) << 9 | (uint32_t)(m->data != 0u) << 10 | (m->cmd & 63u) << 11 |
           m->count << 17;
}

static uint32_t on_read(struct kw_regfile *f, uint32_t off, uint32_t val)
{
    const struct dw_mshc_model *m = f->owner;

    switch (off) {
    case CTRL:    return val | (now(m) < m->reset_until ? 7u : 0u);
    case CMD:     return (val & ~CMD_START) | (m->pending || m->sticky || m->stuck ? CMD_START : 0u);
    case MINTSTS: return m->rint & reg(m, INTMASK);
    case RINTSTS: return m->rint;
    case STATUS:  return status(m);
    case VERID:   return m->verid;
    case HCON:    return 1u | m->data_width << 7 | ((m->options & DW_MODEL_IDMAC64) != 0u ? 1u << 27 : 0u);
    case BMOD:    return val | (reg(m, FIFOTH) >> 28 & 7u) << 8;
    case IDSTS:   return m->idsts;
    default:      return val;
    }
}

static void write_ctrl(struct dw_mshc_model *m, uint32_t val)
{
    if ((val & 7u) == 0u)
        return;
    m->reset_until = now(m) + 1u;
    if (m->fault.stuck_resets != 0u) {
        m->fault.stuck_resets--;
        m->reset_until = ~0ull;
    }
    if ((val & 1u) != 0u) {
        /* Commands, data path and the card clock domain. The clock pauses until the next clock command. The device is not
         * told: it keeps its state, and a pause is allowed at any time.
         * 명령과 데이터 경로, 카드 클록 도메인을 처리한다. 클록은 다음 클록 명령까지 멈춘다. 언제든 멈출 수 있고 장치는 상태를
         * 유지하므로 따로 알리지 않는다. */
        m->resets++;
        m->pending = m->sticky = m->stuck = 0;
        m->running = 0;
        m->data = 0;
        m->sh_div = m->sh_ena = 0;
        m->halted = m->torn = 0;
    }
    if ((val & 2u) != 0u) {
        m->fifo_resets++;
        m->head = m->count = 0;
        if (m->data == 1u && m->bytes_left == 0u)
            m->data = 0;                /* only the drain was missing / 비우는 작업만 남았다. */
    }
    if ((val & 4u) != 0u) {
        m->dma_resets++;
        if (m->dma && m->data != 0u) {
            m->data = 3;
            m->torn = 1;
        }
        m->dma = 0;
    }
}

static void on_write(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t val)
{
    struct dw_mshc_model *m = f->owner;

    switch (off) {
    case CTRL:
        write_ctrl(m, val);
        break;
    case CMD:
        m->sticky = m->stuck = 0;
        if ((val & CMD_START) == 0u)
            break;
        m->issued++;
        m->pending = 1;
        m->take_at = now(m) + m->start_us;
        break;
    case CTYPE:
        drive_bus(m);
        break;
    case RINTSTS:
        m->rint &= ~val;
        break;
    case FIFOTH:
        if (m->data != 0u)
            bad(m, "dw_mshc: FIFOTH written during a transfer", old, val);
        break;
    case RST_N:
        if ((old & 1u) != 0u && (val & 1u) == 0u) {
            m->rst_low_at = now(m);
        } else if ((old & 1u) == 0u && (val & 1u) != 0u) {
            if (now(m) - m->rst_low_at < 1u)
                bad(m, "dw_mshc: RST_n was low for less than 1 us", 0, 0);
            m->rst_high_at = now(m);
            emmc_card_rst_n(m->card, now(m));
        }
        break;
    case BMOD:
        if ((val & 1u) != 0u) {
            if (m->dma && m->data != 0u)
                m->data = 3;
            m->torn = 0;
        }
        break;
    case IDSTS:
        m->idsts &= ~val;
        break;
    default:
        break;
    }
}

/* The registers that a pending command locks.
 * 대기 중인 명령이 잠그는 레지스터 */
static int locked(uint32_t off)
{
    return off == CLKDIV || off == CLKSRC || off == CLKENA || off == TMOUT || off == CTYPE || off == BLKSIZ || off == BYTCNT ||
           off == CMDARG || off == CMD;
}

static int is_window(struct dw_mshc_model *m, uint32_t off, uint32_t bytes)
{
    if (off != ((m->verid & 0xFFFFu) < 0x240Au ? 0x100u : 0x200u) || bytes != 4u)
        return 0;
    if ((reg(m, CTRL) & CTRL_IDMAC) != 0u)
        bad(m, "dw_mshc: the FIFO window is closed while the internal DMA is selected", off, 0);
    m->pio_words++;
    return 1;
}

static uint32_t rd(void *model, uint32_t off, uint32_t bytes)
{
    struct dw_mshc_model *m = model;
    uint32_t v = 0;

    run(m);
    if (!is_window(m, off, bytes)) {
        v = kw_regfile_read(&m->regs, off, bytes);
    } else if (m->count == 0u || m->data == 2u) {
        m->rint |= FRUN;
        bad(m, "dw_mshc: read of an empty FIFO", m->count, m->data);
    } else {
        v = m->fifo[m->head];
        m->head = (m->head + 1u) % m->fifo_depth;
        m->count--;
        if (m->data == 1u && m->bytes_left == 0u && m->count == 0u)
            m->data = 0;
    }
    levels(m);
    return v;
}

static void wr(void *model, uint32_t off, uint32_t bytes, uint32_t val)
{
    struct dw_mshc_model *m = model;

    run(m);
    if (is_window(m, off, bytes)) {
        if (m->count == m->fifo_depth || m->data != 2u || m->host_words == 0u) {
            m->rint |= FRUN;
            bad(m, "dw_mshc: write to a full FIFO, or of a word that no transfer needs", m->count, m->data);
        } else {
            m->fifo[(m->head + m->count++) % m->fifo_depth] = val;
            m->host_words--;
        }
    } else if (locked(off) && (m->pending || m->stuck) && !(off == CMD && m->stuck)) {
        m->rint |= HLE;
        bad(m, "dw_mshc: write to a register that the start bit locks", off, val);
    } else if (now(m) < m->reset_until && off != CTRL && m->reset_until != ~0ull) {
        bad(m, "dw_mshc: write during a reset", off, val);
    } else {
        kw_regfile_write(&m->regs, off, bytes, val);
    }
    levels(m);
}

void dw_mshc_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct dw_mshc_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->irq = cfg->irq[0];
    m->card = cfg->link[0];
    m->cclk_in = cfg->param[0] != 0u ? cfg->param[0] : 104000000u;
    m->verid = cfg->param[1] != 0u ? cfg->param[1] : 0x5342270Au;
    m->data_width = cfg->param[2] != 0u ? cfg->param[2] : 1u;
    m->fifo_depth = cfg->param[3] != 0u ? cfg->param[3] : 32u;
    m->options = cfg->param[4];
    m->start_us = cfg->param[5] != 0u ? cfg->param[5] : 1u;
    m->cmd_us = cfg->param[6] != 0u ? cfg->param[6] : 2u;
    m->block_us = cfg->param[7] != 0u ? cfg->param[7] : 2u;
    kw_regfile_init(&m->regs, defs, DW_MODEL_REGS, m->val, env, m);
    kw_regfile_set(&m->regs, FIFOTH, (m->fifo_depth - 1u) << 16 & 0x0FFF0000u);
    m->regs.on_read = on_read;
    m->regs.on_write = on_write;
}

const struct kw_sim_model_ops dw_mshc_model_ops = { rd, wr, tick };
const struct kw_sim_model_desc dw_mshc_model_desc = { "dw_mshc", sizeof(struct dw_mshc_model), &dw_mshc_model_ops,
                                                      dw_mshc_model_init };

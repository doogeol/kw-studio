/* Behavioural model of the Synopsys DWC_mshc, see dwcmshc_model.h. It depends only on kw_sim_model.h and on the model of the
 * device.
 * Synopsys DWC_mshc의 동작 모델이다. dwcmshc_model.h를 참고한다. kw_sim_model.h와 장치 모델에만 의존한다. */
#include <string.h>
#include <kw/reg.h>
#include "dwcmshc_model.h"

#define BLKSZ   0x04u
#define BLKCNT  0x06u
#define ARG     0x08u
#define MODE    0x0Cu
#define MODE_DMA    0x0001u
#define MODE_BCE    0x0002u
#define MODE_AUTO   0x000Cu
#define MODE_READ   0x0010u
#define MODE_MULTI  0x0020u
#define CMD     0x0Eu
#define CMD_TYPE    0x0003u
#define CMD_CRC     0x0008u
#define CMD_INDEX   0x0010u
#define CMD_DATA    0x0020u
#define CMD_ABORT   0x00C0u
#define RESP    0x10u
#define BUF     0x20u
#define PSTATE  0x24u
#define HC1     0x28u
#define PWR     0x29u
#define CLK     0x2Cu
#define CLK_INT     0x0001u
#define CLK_STABLE  0x0002u
#define CLK_SD      0x0004u
#define CLK_PLL     0x0008u
#define TOUT    0x2Eu
#define SWRST   0x2Fu
#define NIS     0x30u
#define N_CMD       0x0001u
#define N_XFER      0x0002u
#define N_DMA       0x0008u
#define N_WR        0x0010u
#define N_RD        0x0020u
#define EIS     0x32u
#define E_CTOUT     0x0001u
#define E_CCRC      0x0002u
#define E_CEND      0x0004u
#define E_CINDEX    0x0008u
#define E_CMD       0x000Fu
#define E_DTOUT     0x0010u
#define E_DCRC      0x0020u
#define E_DATA      0x0270u             /* the errors that stop the data phase / 데이터 단계를 중단하는 오류 */
#define E_ADMA      0x0200u
#define NIE     0x34u
#define EIE     0x36u
#define NSIG    0x38u
#define ESIG    0x3Au
#define HC2     0x3Eu
#define CAPS    0x40u
#define FORCE   0x52u
#define ADMAERR 0x54u
#define ADMAPTR 0x58u
#define VPTR    0xE8u
#define VERSION 0xFEu
#define V_SIZE      0x48u               /* of the vendor area / 공급업체 전용 영역의 값 */
#define V_EMMC      0x2Cu
#define V_RST_N     0x0004u
#define V_RST_OE    0x0008u

enum { C_IDLE, C_SENT, C_HELD };        /* CMD line: free; the response is under way; blocked until its reset, or for ever
                                         * CMD 라인은 유휴 상태, 응답 전송 중, 리셋 때까지 또는 영구 차단 상태 중 하나다. */
enum { D_IDLE, D_ARMED,                 /* DAT lines: free; the command of this transfer has no response yet
                                         * DAT 라인은 유휴 상태이거나 이 전송의 명령에 아직 응답이 없는 상태다. */
       D_RX, D_RXFULL, D_SILENT,        /* a block comes in; it waits for the driver; the device sends nothing
                                         * 블록이 들어오거나 드라이버를 기다리거나 장치가 아무것도 보내지 않는다. */
       D_TXEMPTY, D_TXWAIT, D_TX,       /* the buffer waits for the driver; for the device; a block goes out
                                         * 버퍼가 드라이버 또는 장치를 기다리거나 블록이 나간다. */
       D_PROG, D_BUSY,                  /* the device programs the last block; busy after a response
                                         * 장치가 마지막 블록을 프로그램하거나 응답 후 사용 중이다. */
       D_HELD };                        /* an error: blocked until the reset of the lines
                                         * 오류가 나서 라인을 리셋할 때까지 차단된다. */

static uint32_t r16(const struct dwcmshc_model *m, uint32_t off) { return m->reg[off] | (uint32_t)m->reg[off + 1u] << 8; }
static uint32_t r32(const struct dwcmshc_model *m, uint32_t off) { return r16(m, off) | r16(m, off + 2u) << 16; }
static void w32(struct dwcmshc_model *m, uint32_t off, uint32_t v)
{
    uint32_t i;

    for (i = 0; i < 4u; i++)
        m->reg[off + i] = (uint8_t)(v >> 8u * i);
}
static uint64_t now(const struct dwcmshc_model *m) { return m->env->now_us(m->env->host); }
static void bad(const struct dwcmshc_model *m, const char *what, uint32_t a, uint32_t b)
{
    m->env->violation(m->env->host, what, a, b);
}

/* ---- status -----------------------------------------------------------------------------------------------------------
 * 상태 */
static void line(struct dwcmshc_model *m)
{
    uint8_t level = (m->nis & r16(m, NSIG) & 0x7FFFu) != 0u || (m->eis & r16(m, ESIG)) != 0u;

    if (level != m->level) {
        m->level = level;
        m->env->irq_set(m->env->host, m->irq, level);
    }
}

/* An event reaches the status only through its status enable.
 * 이벤트는 해당 상태 활성화 비트가 켜져 있어야 상태에 반영된다. */
static void raise(struct dwcmshc_model *m, uint32_t normal, uint32_t error)
{
    normal &= r16(m, NIE);
    error &= r16(m, EIE);
    m->nis_seen &= (uint16_t)~(normal & ~m->nis);
    m->eis_seen &= (uint16_t)~(error & ~m->eis);
    m->nis |= (uint16_t)normal;
    m->eis |= (uint16_t)error;
}

/* ---- bus --------------------------------------------------------------------------------------------------------------
 * 버스 */
static int inserted(const struct dwcmshc_model *m)
{
    return (m->reg[HC1] & 0x80u) != 0u ? (m->reg[HC1] & 0x40u) != 0u : (m->param[DWCMSHC_P_FLAGS] & DWCMSHC_PF_PIN_OPEN) == 0u;
}

static int stable(const struct dwcmshc_model *m)
{
    return (m->reg[CLK] & CLK_INT) != 0u && !m->fault.clock_stuck && now(m) >= m->stable_at;
}

uint32_t dwcmshc_model_sd_hz(const struct dwcmshc_model *m)
{
    uint32_t clk = r16(m, CLK), n = clk >> 8 | (clk >> 6 & 3u) << 8;
    uint32_t hz = m->core_hz != NULL ? m->core_hz(m->clock_arg) : m->param[DWCMSHC_P_CORE_HZ];

    if ((clk & CLK_SD) == 0u || !stable(m) || (m->reg[PWR] & 1u) == 0u ||
        ((m->param[DWCMSHC_P_FLAGS] & DWCMSHC_PF_NEED_PLL) != 0u && (clk & CLK_PLL) == 0u))
        return 0u;
    return n != 0u ? hz / (2u * n) : hz;
}

static uint32_t width(const struct dwcmshc_model *m) { return m->reg[HC1] & 0x20u ? 8u : m->reg[HC1] & 0x02u ? 4u : 1u; }

static void drive(struct dwcmshc_model *m)
{
    uint32_t hz = dwcmshc_model_sd_hz(m), mode = m->reg[HC2] & 7u;

    if (mode > 1u)
        bad(m, "dwcmshc: a speed mode that this model does not have", mode, 0);
    if (hz != m->bus_hz || width(m) != m->bus_width || mode != m->bus_mode) {
        m->bus_hz = hz;
        m->bus_width = (uint8_t)width(m);
        m->bus_mode = (uint8_t)mode;
        emmc_card_bus(m->card, hz, m->bus_width, m->bus_mode);
    }
}

/* Microseconds for so many card clocks, rounded up.
 * 지정한 카드 클록 수에 해당하는 시간을 마이크로초 단위로 올림한다. */
static uint32_t clocks_us(const struct dwcmshc_model *m, uint32_t n)
{
    uint32_t hz = dwcmshc_model_sd_hz(m);

    return hz == 0u ? 1u : (uint32_t)(((uint64_t)n * 1000000u + hz - 1u) / hz);
}
static uint32_t block_us(const struct dwcmshc_model *m) { return clocks_us(m, 4096u / width(m) + 24u); }

/* The device sees time that never goes back.
 * 장치가 보는 시간은 뒤로 가지 않는다. */
static uint64_t card_time(struct dwcmshc_model *m, uint64_t t)
{
    if (t > m->card_now)
        m->card_now = t;
    return m->card_now;
}
static int busy(struct dwcmshc_model *m, uint64_t t) { return emmc_card_dat0_low(m->card, card_time(m, t)); }

/* ---- ADMA2 ------------------------------------------------------------------------------------------------------------
 * ADMA2 처리 */
static void adma_error(struct dwcmshc_model *m, uint32_t state)
{
    m->reg[ADMAERR] = (uint8_t)state;
    raise(m, 0, E_ADMA);
    m->dstate = D_HELD;
}

/* The next line that transfers data. 0: there is none, or the error is reported.
 * 다음으로 데이터를 전송할 행이다. 0이면 해당 행이 없거나 오류를 보고했다. */
static int adma_fetch(struct dwcmshc_model *m)
{
    uint8_t b[8];
    uint32_t w, act, guard;

    for (guard = 0; guard < 64u && !m->line_end; guard++) {
        if (m->env->mem_read(m->env->host, m->line_addr, b, 8) != 0) {
            adma_error(m, 1u);
            return 0;
        }
        w = b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
        m->seg_addr = b[4] | (uint32_t)b[5] << 8 | (uint32_t)b[6] << 16 | (uint32_t)b[7] << 24;
        if (m->ndesc < 8u) {
            m->desc[m->ndesc][0] = w;
            m->desc[m->ndesc][1] = m->seg_addr;
        }
        m->ndesc++;
        if ((w & 1u) == 0u) {
            adma_error(m, 1u);
            return 0;
        }
        if ((w & 0xFFC8u) != 0u || (m->seg_addr & 3u) != 0u)
            bad(m, "dwcmshc: reserved bits of an ADMA2 line, or an address that is no multiple of 4", w, m->seg_addr);
        act = w >> 4 & 3u;
        m->line_end = (w >> 1 & 1u) != 0u;
        m->line_addr = act == 3u ? m->seg_addr : m->line_addr + 8u;
        w32(m, ADMAPTR, m->line_addr);
        if (act == 2u) {
            m->line_left = w >> 16 != 0u ? w >> 16 : 65536u;
            return 1;
        }
    }
    return 0;
}

/* Moves the block between the buffer and memory. 0: an error, which is reported.
 * 버퍼와 메모리 사이에서 블록을 옮긴다. 0이면 오류가 발생해 보고했다. */
static int adma_move(struct dwcmshc_model *m)
{
    uint32_t at = 0, n;
    int r;

    while (at < 512u) {
        if (m->line_left == 0u && !adma_fetch(m)) {
            if (m->dstate != D_HELD) {
                bad(m, "dwcmshc: the lines of an ADMA2 table are no whole number of blocks", at, 0);
                m->dstate = D_HELD;
            }
            return 0;
        }
        n = 512u - at < m->line_left ? 512u - at : m->line_left;
        r = (m->mode & MODE_READ) != 0u ? m->env->mem_write(m->env->host, m->seg_addr, m->buf + at, n)
                                        : m->env->mem_read(m->env->host, m->seg_addr, m->buf + at, n);
        if (r != 0) {
            adma_error(m, 3u);
            return 0;
        }
        at += n;
        m->seg_addr += n;
        m->line_left -= n;
    }
    m->dma_blocks++;
    m->left = m->line_left == 0u && m->line_end ? 0u : 0xFFFFFFFFu;
    if (m->left != 0u && (m->mode & MODE_MULTI) == 0u)
        bad(m, "dwcmshc: an ADMA2 table of several blocks for a single-block transfer", m->mode, 0);
    return 1;
}

/* ---- data phase -------------------------------------------------------------------------------------------------------
 * 데이터 단계 */
static void wait_limit(struct dwcmshc_model *m, uint64_t t)
{
    m->deadline = t + ((uint64_t)1000000u << (13u + (m->reg[TOUT] & 15u))) / m->param[DWCMSHC_P_TMCLK];
}

static void data_done(struct dwcmshc_model *m)
{
    m->dstate = D_IDLE;
    if (!m->fault.lost_xfer)
        raise(m, N_XFER, m->fault.tout_too ? E_DTOUT : 0u);
}

/* The error bits of a test or of the device: the transfer stops and holds the lines.
 * 테스트 또는 장치의 오류 비트다. 전송이 멈추고 라인을 점유한다. */
static void data_error(struct dwcmshc_model *m, uint32_t error)
{
    m->dstate = D_HELD;
    raise(m, 0, error);
}

static void next_rx(struct dwcmshc_model *m, uint64_t t)
{
    m->dstate = D_RX;
    m->data_at = t + block_us(m);
}

static void next_tx(struct dwcmshc_model *m, uint64_t t)
{
    if ((m->mode & MODE_DMA) == 0u) {
        m->pos = 0;
        m->dstate = D_TXEMPTY;
        raise(m, N_WR, 0);
    } else if (adma_move(m)) {
        m->dstate = D_TXWAIT;
        wait_limit(m, t);
    }
}

static void data_start(struct dwcmshc_model *m, uint64_t t)
{
    if (m->fault.force_data != 0u) {
        data_error(m, m->fault.force_data);
        m->fault.force_data = 0;
    } else if (m->left == 0u) {
        data_done(m);                   /* a count of 0 / 개수가 0인 경우 */
    } else if ((m->mode & MODE_READ) != 0u) {
        next_rx(m, t);
    } else {
        next_tx(m, t);
    }
}

static void rx_block(struct dwcmshc_model *m, uint64_t t)
{
    int r = emmc_card_read_block(m->card, m->buf, card_time(m, t));

    if (r == 0) {
        m->dstate = D_SILENT;
        wait_limit(m, t);
    } else if (r < 0) {
        data_error(m, E_DCRC);
    } else if ((m->mode & MODE_DMA) == 0u) {
        m->pos = 0;
        m->dstate = D_RXFULL;
        raise(m, N_RD, 0);
    } else if (adma_move(m)) {
        if (m->left == 0u)
            data_done(m);
        else
            next_rx(m, t);
    }
}

static void tx_block(struct dwcmshc_model *m, uint64_t t)
{
    int r = emmc_card_write_block(m->card, m->buf, card_time(m, t));

    if (r != 2) {                       /* negative CRC status; none at all is a time-out and, on the DWC, also a CRC error
                                         * CRC 실패 상태다. 상태 자체가 없으면 타임아웃이며 DWC에서는 CRC 오류이기도 하다. */
        data_error(m, r == 0 ? E_DCRC | E_DTOUT : E_DCRC);
        return;
    }
    if ((m->mode & MODE_DMA) == 0u && m->left != 0xFFFFFFFFu)
        m->left--;
    if (m->left != 0u) {
        next_tx(m, t);
    } else {
        m->dstate = D_PROG;
        wait_limit(m, t);
    }
}

/* The driver has emptied or filled the buffer.
 * 드라이버가 버퍼를 비우거나 채웠다. */
static void buffer_done(struct dwcmshc_model *m)
{
    m->pio_blocks++;
    if (m->dstate == D_TXEMPTY) {
        m->dstate = D_TXWAIT;
        wait_limit(m, now(m));
        return;
    }
    if (m->left != 0xFFFFFFFFu)
        m->left--;
    if (m->left == 0u)
        data_done(m);
    else
        next_rx(m, now(m));
}

/* ---- commands ---------------------------------------------------------------------------------------------------------
 * 명령 */
static void response(struct dwcmshc_model *m, uint64_t t)
{
    uint32_t resp[4], index = m->cmd >> 8 & 63u, type = m->cmd & CMD_TYPE, error = 0, i;
    int crc_ok = 1, kind = emmc_card_cmd(m->card, (uint8_t)index, m->arg, resp, &crc_ok, card_time(m, t));

    if (type != 0u) {
        if (kind == EMMC_RSP_NONE) {
            error = E_CTOUT;
        } else {
            if ((kind == EMMC_RSP_136) != (type == 1u)) {
                error |= E_CEND;                                /* the end bit is not where the controller looks
                                                                 * 종료 비트가 컨트롤러가 확인하는 위치에 없다. */
            } else if (kind == EMMC_RSP_48) {
                w32(m, RESP, resp[0]);
            } else {                                            /* bits 127:8 from bit 0 on; the last byte is not touched
                                                                 * 비트 127:8을 비트 0부터 넣고 마지막 바이트는 건드리지
                                                                 * 않는다. */
                for (i = 0; i < 15u; i++)
                    m->reg[RESP + i] = (uint8_t)(resp[(i + 1u) / 4u] >> 8u * ((i + 1u) % 4u));
            }
            if ((m->cmd & CMD_CRC) != 0u && !crc_ok)
                error |= E_CCRC;
            if ((m->cmd & CMD_INDEX) != 0u && (kind == EMMC_RSP_136 || index == 1u))
                error |= E_CINDEX;                              /* these carry 111111b in place of the index
                                                                 * 여기에는 인덱스 대신 111111b가 들어간다. */
        }
    }
    if ((m->cmd & CMD_DATA) != 0u) {
        error |= m->fault.force_cmd;
        m->fault.force_cmd = 0;
    }
    if (error != 0u) {
        raise(m, (error & E_CTOUT) == 0u || m->fault.complete_too ? N_CMD : 0u, error);
        m->cstate = C_HELD;
        if (m->dstate == D_ARMED)
            m->dstate = D_HELD;
        return;
    }
    m->cstate = C_IDLE;
    raise(m, N_CMD, 0);
    if ((m->cmd & CMD_DATA) != 0u) {
        data_start(m, t);
    } else if (type == 3u) {
        m->dstate = D_BUSY;
        wait_limit(m, t);
    }
}

static void launch(struct dwcmshc_model *m)
{
    struct dwcmshc_model_cmd *e = &m->log[m->nlog];
    uint32_t mode = r16(m, MODE), type;

    m->nlog++;
    if (m->nlog <= DWCMSHC_MODEL_LOG)
        *e = (struct dwcmshc_model_cmd){ .xfer = r32(m, MODE), .arg = r32(m, ARG), .sd_hz = dwcmshc_model_sd_hz(m),
                                         .nie = (uint16_t)r16(m, NIE), .eie = (uint16_t)r16(m, EIE),
                                         .nsig = (uint16_t)r16(m, NSIG), .esig = (uint16_t)r16(m, ESIG),
                                         .blksz = (uint16_t)r16(m, BLKSZ), .blkcnt = (uint16_t)r16(m, BLKCNT) };
    if (m->cstate != C_IDLE) {
        bad(m, "dwcmshc: a command while Command Inhibit (CMD) is 1", r16(m, CMD), 0);
        return;
    }
    if ((m->nis & 0x7FFFu) != 0u || m->eis != 0u)
        bad(m, "dwcmshc: a command with status bits of the one before", m->nis, m->eis);
    m->cmd = (uint16_t)r16(m, CMD);
    m->arg = r32(m, ARG);
    type = m->cmd & CMD_TYPE;
    if ((m->cmd & CMD_ABORT) == CMD_ABORT && m->dstate != D_IDLE)
        m->dstate = D_HELD;
    else if ((m->cmd & CMD_DATA) != 0u || type == 3u) {
        if (m->dstate != D_IDLE) {
            bad(m, "dwcmshc: a command that uses the data lines while Command Inhibit (DAT) is 1", m->cmd, m->dstate);
            return;
        }
        m->dstate = D_ARMED;
    }
    if ((type == 0u || type == 1u) && (m->cmd & CMD_INDEX) != 0u)
        bad(m, "dwcmshc: index check for a response without an index", m->cmd, 0);
    if (type == 0u && (m->cmd & (CMD_CRC | CMD_DATA)) != 0u)
        bad(m, "dwcmshc: CRC check or data for a command without a response", m->cmd, 0);
    if ((m->cmd & CMD_DATA) != 0u) {
        m->mode = (uint16_t)mode;
        if ((mode & ~(uint32_t)(MODE_DMA | MODE_BCE | MODE_READ | MODE_MULTI)) != 0u)
            bad(m, "dwcmshc: automatic commands and response checks are not modelled", mode, 0);
        if (r16(m, BLKSZ) != 512u)
            bad(m, "dwcmshc: the block size is not 512", r16(m, BLKSZ), 0);
        m->left = (mode & MODE_MULTI) == 0u ? 1u : (mode & MODE_BCE) != 0u ? r16(m, BLKCNT) : 0xFFFFFFFFu;
        if ((mode & MODE_DMA) != 0u) {
            if ((m->reg[HC1] & 0x18u) != 0x10u || (m->param[DWCMSHC_P_CAPS] & KW_BIT(19)) == 0u)
                bad(m, "dwcmshc: DMA is enabled, but ADMA2 is not selected or not there", m->reg[HC1], 0);
            if ((mode & MODE_BCE) != 0u)
                bad(m, "dwcmshc: Block Count Enable together with ADMA2", mode, 0);
            m->line_addr = r32(m, ADMAPTR) & ~3u;
            m->line_left = 0;
            m->line_end = 0;
            m->ndesc = 0;
        }
    } else if (mode != 0u && m->dstate == D_IDLE) {
        bad(m, "dwcmshc: the transfer mode of an older command", mode, m->cmd);
    }
    if (m->rst_low || now(m) < m->rst_high_at)
        bad(m, "dwcmshc: a command within 200 us of a reset of the device", m->cmd, 0);
    if (dwcmshc_model_sd_hz(m) == 0u || !inserted(m)) {
        m->cstate = C_HELD;             /* no card clock, no power, "no card": it never completes
                                         * 카드 클록이나 전원이 없거나 카드 없음 상태이면 끝내 완료되지 않는다. */
        return;
    }
    m->cstate = C_SENT;
    m->cmd_at = now(m) + clocks_us(m, 48u + 64u + (type == 1u ? 136u : 48u));
}

/* Everything that is due. 0: nothing was.
 * 처리할 시점이 된 작업을 모두 처리한다. 0이면 처리할 일이 없었다. */
static int step(struct dwcmshc_model *m, uint64_t t)
{
    if (m->cstate == C_SENT && t >= m->cmd_at) {
        response(m, m->cmd_at);
        return 1;
    }
    switch (m->dstate) {
    case D_RX:
        if (t < m->data_at)
            return 0;
        rx_block(m, m->data_at);
        return 1;
    case D_TX:
        if (t < m->data_at)
            return 0;
        tx_block(m, m->data_at);
        return 1;
    case D_TXWAIT:
        if (!busy(m, t)) {
            m->dstate = D_TX;
            m->data_at = t + block_us(m);
            return 1;
        }
        break;
    case D_PROG:
    case D_BUSY:
        if (!busy(m, t)) {
            data_done(m);
            return 1;
        }
        break;
    case D_SILENT:
        break;
    default:
        return 0;
    }
    if (t >= m->deadline && (r16(m, EIE) & E_DTOUT) != 0u) {
        data_error(m, E_DTOUT);
        return 1;
    }
    return 0;
}

static void run(struct dwcmshc_model *m)
{
    uint64_t t = now(m);

    while (step(m, t)) {
    }
    if (t >= m->swrst_at)
        m->swrst = m->fault.reset_stuck;
    if ((m->reg[CLK] & CLK_SD) != 0u)
        drive(m);                       /* the internal clock may have become stable with the output already open
                                         * 출력이 이미 열린 상태에서 내부 클록이 안정됐을 수도 있다. */
    line(m);
}

/* ---- registers --------------------------------------------------------------------------------------------------------
 * 레지스터 */
static uint32_t vendor(const struct dwcmshc_model *m) { return m->param[DWCMSHC_P_VENDOR]; }
static int in_vendor(const struct dwcmshc_model *m, uint32_t off)
{
    return vendor(m) != 0u && off >= vendor(m) && off < vendor(m) + V_SIZE;
}
static int exists(const struct dwcmshc_model *m, uint32_t off)
{
    return off < 0x70u || (off >= 0xE6u && off < 0xECu) || (off >= 0xFCu && off < 0x100u) || in_vendor(m, off);
}

static uint32_t pstate(const struct dwcmshc_model *m)
{
    uint32_t v = 0x01EA00F0u;           /* CMD, DAT7..1 high; not write protected; card detect settled
                                         * CMD와 DAT7..1은 High이고 쓰기 보호는 꺼졌으며 카드 감지는 안정됐다. */

    if (m->cstate != C_IDLE || m->fault.inhibit_stuck)
        v |= KW_BIT(0);
    if (m->dstate != D_IDLE)
        v |= KW_BIT(1) | KW_BIT(2) | ((m->mode & MODE_READ) != 0u ? KW_BIT(9) : m->dstate != D_BUSY ? KW_BIT(8) : 0u);
    if (m->dstate == D_TXEMPTY)
        v |= KW_BIT(10);
    if (m->dstate == D_RXFULL)
        v |= KW_BIT(11);
    if (inserted(m))
        v |= KW_BIT(16) | KW_BIT(18);
    if ((m->reg[PWR] & 1u) == 0u || !emmc_card_dat0_low(m->card, now(m) > m->card_now ? now(m) : m->card_now))
        v |= KW_BIT(20);
    if (now(m) < m->levels_at)
        v ^= 0x00F00000u;
    return v;
}

static uint8_t get8(const struct dwcmshc_model *m, uint32_t off)
{
    if (off >= PSTATE && off < PSTATE + 4u)
        return (uint8_t)(pstate(m) >> 8u * (off - PSTATE));
    switch (off) {
    case CLK:       return (uint8_t)((m->reg[CLK] & ~CLK_STABLE) | (stable(m) ? CLK_STABLE : 0u));
    case SWRST:     return m->swrst;
    case NIS:       return (uint8_t)m->nis;
    case NIS + 1u:  return (uint8_t)(m->nis >> 8 | (m->eis != 0u ? 0x80u : 0u));
    case EIS:       return (uint8_t)m->eis;
    case EIS + 1u:  return (uint8_t)(m->eis >> 8);
    default:        return m->reg[off];
    }
}

uint32_t dwcmshc_model_get(const struct dwcmshc_model *m, uint32_t off, uint32_t w)
{
    uint32_t i, v = 0;

    for (i = 0; i < w; i++)
        v |= (uint32_t)get8(m, off + i) << 8u * i;
    return v;
}

static void constants(struct dwcmshc_model *m)
{
    w32(m, CAPS, m->param[DWCMSHC_P_CAPS]);
    if ((m->param[DWCMSHC_P_FLAGS] & DWCMSHC_PF_NO_POINTER) == 0u) {
        m->reg[VPTR] = (uint8_t)vendor(m);
        m->reg[VPTR + 1u] = (uint8_t)(vendor(m) >> 8);
    }
    m->reg[VERSION] = (uint8_t)m->param[DWCMSHC_P_VERSION];
    m->reg[VERSION + 1u] = (uint8_t)(m->param[DWCMSHC_P_VERSION] >> 8);
    if (vendor(m) != 0u)
        w32(m, vendor(m), 0x3138302Au);
}

/* The reset pin of the device: low for at least 1 us, then 200 us until the first command.
 * 장치의 리셋 핀은 최소 1 us 동안 Low로 유지한 뒤 첫 명령까지 200 us를 기다린다. */
static void reset_pin(struct dwcmshc_model *m)
{
    uint32_t v = r16(m, vendor(m) + V_EMMC);
    int low = (m->param[DWCMSHC_P_FLAGS] & DWCMSHC_PF_NO_RST) == 0u && (v & V_RST_OE) != 0u && (v & V_RST_N) == 0u;

    if (low && !m->rst_low)
        m->rst_low_at = now(m);
    if (!low && m->rst_low) {
        if (now(m) - m->rst_low_at < 1u)
            bad(m, "dwcmshc: a pulse on the reset pin below 1 us", 0, 0);
        m->rst_pulses++;
        m->rst_high_at = now(m) + 200u;
        emmc_card_rst_n(m->card, card_time(m, now(m)));
    }
    m->rst_low = (uint8_t)low;
}

static void soft_reset(struct dwcmshc_model *m, uint32_t bits)
{
    if ((bits & 1u) != 0u) {
        m->resets[0]++;
        memset(m->reg, 0, sizeof m->reg);
        constants(m);
        m->nis = m->eis = 0;
        m->cstate = C_IDLE;
        m->dstate = D_IDLE;
        m->rst_low = 0;
        drive(m);
    }
    if ((bits & 2u) != 0u) {
        m->resets[1]++;
        m->nis &= (uint16_t)~N_CMD;
        m->cstate = C_IDLE;
        if (m->dstate == D_ARMED)
            m->dstate = D_HELD;
    }
    if ((bits & 4u) != 0u) {
        m->resets[2]++;
        m->nis &= (uint16_t)~(N_XFER | 0x0004u | N_DMA | N_WR | N_RD);
        m->dstate = D_IDLE;
    }
    m->swrst = (uint8_t)bits;
    m->swrst_at = now(m) + 2u;
    if ((bits & 6u) != 0u)
        m->levels_at = m->swrst_at + 40u;
}

static void put8(struct dwcmshc_model *m, uint32_t off, uint8_t v)
{
    uint8_t old = m->reg[off];

    if (in_vendor(m, off)) {
        m->vendor_writes++;
        m->reg[off] = v;
        if (off == vendor(m) + V_EMMC) {
            if ((m->param[DWCMSHC_P_FLAGS] & DWCMSHC_PF_NO_RST) != 0u)
                m->reg[off] = v & 0x03u;
            reset_pin(m);
        }
        return;
    }
    switch (off) {
    case BLKSZ: case BLKSZ + 1u: case BLKCNT: case BLKCNT + 1u: case MODE: case MODE + 1u:
        if (m->dstate == D_IDLE)        /* else the write is ignored / 그 외에는 쓰기를 무시한다. */
            m->reg[off] = v;
        return;
    case CMD + 1u:
        m->reg[off] = v & 0x3Fu;
        launch(m);
        return;
    case HC1:
        m->reg[off] = v;
        if (((old ^ v) & 0x18u) != 0u && m->dstate != D_IDLE)
            bad(m, "dwcmshc: DMA Select changed during a transfer", old, v);
        break;
    case PWR:
        m->reg[off] = inserted(m) ? v : v & 0xFEu;
        if ((m->reg[off] & 1u) == 0u)
            m->reg[CLK] &= (uint8_t)~CLK_SD;
        break;
    case CLK:
        if ((v & CLK_SD) != 0u && !inserted(m))
            v &= (uint8_t)~CLK_SD;
        if ((v & CLK_SD) != 0u && !stable(m))
            bad(m, "dwcmshc: SD Clock Enable before the internal clock is stable", v, 0);
        if (((old ^ v) & (CLK_INT | CLK_PLL)) != 0u)
            m->stable_at = now(m) + m->param[DWCMSHC_P_STABLE_US];
        m->reg[off] = v & (uint8_t)~CLK_STABLE;
        if ((old & v & CLK_SD) != 0u && ((old ^ v) & 0xE0u) != 0u)
            bad(m, "dwcmshc: the divider changed while the card clock runs", old, v);
        break;
    case CLK + 1u:
        if (old != v && (m->reg[CLK] & CLK_SD) != 0u && dwcmshc_model_sd_hz(m) != 0u)
            bad(m, "dwcmshc: the divider changed while the card clock runs", old, v);
        m->reg[off] = v;
        break;
    case TOUT:
        if (old != v && (r16(m, EIE) & E_DTOUT) != 0u)
            bad(m, "dwcmshc: Timeout Control changed with its error enabled", old, v);
        if ((v & 15u) == 15u)
            bad(m, "dwcmshc: a reserved value of Timeout Control", v, 0);
        m->reg[off] = v & 15u;
        return;
    case SWRST:
        soft_reset(m, v & 7u);
        return;
    case NIS:
        m->nis &= (uint16_t)~v;
        return;
    case EIS:
        m->eis &= (uint16_t)~v;
        return;
    case EIS + 1u:
        m->eis &= (uint16_t)~((uint32_t)v << 8);
        return;
    case NIE: case NIE + 1u:
        m->reg[off] = off == NIE ? v : v & 0x7Fu;
        m->nis &= (uint16_t)r16(m, NIE);
        return;
    case EIE: case EIE + 1u:
        m->reg[off] = v;
        m->eis &= (uint16_t)r16(m, EIE);
        return;
    case NSIG + 1u:
        m->reg[off] = v & 0x7Fu;
        return;
    case HC2:
        if (((old ^ v) & 7u) != 0u && (m->reg[CLK] & CLK_SD) != 0u)
            bad(m, "dwcmshc: the speed mode changed while the card clock runs", old, v);
        m->reg[off] = v;
        if ((v & 0xC0u) != 0u)
            bad(m, "dwcmshc: tuning is not modelled", v, 0);
        break;
    case HC2 + 1u:
        m->reg[off] = v;
        if ((v & 0xBFu) != 0u)
            bad(m, "dwcmshc: host version 4 and preset values are not modelled", v, 0);
        return;
    case FORCE: case FORCE + 1u:
        raise(m, 0, (uint32_t)v << 8u * (off - FORCE));
        if (off == FORCE && (v & E_CMD) != 0u)
            m->cstate = C_HELD;
        if (((uint32_t)v << 8u * (off - FORCE) & E_DATA) != 0u)
            m->dstate = D_HELD;
        return;
    case ARG: case ARG + 1u: case ARG + 2u: case ARG + 3u: case CMD:
    case NSIG: case ESIG: case ESIG + 1u:
    case ADMAPTR: case ADMAPTR + 1u: case ADMAPTR + 2u: case ADMAPTR + 3u:
        m->reg[off] = v;
        return;
    case NIS + 1u:                      /* nothing there can be cleared / 이곳에는 지울 수 있는 것이 없다. */
        return;
    default:
        bad(m, "dwcmshc: write to a register that is read-only or not modelled", off, v);
        return;
    }
    drive(m);
}

static void check_access(struct dwcmshc_model *m, uint32_t off)
{
    if (m->clocked != NULL && !m->clocked(m->clock_arg))
        bad(m, "dwcmshc: access while the clocks of the block are off", off, 0);
    if (!exists(m, off))
        bad(m, "dwcmshc: there is no such register", off, 0);
}

static uint32_t model_read(void *model, uint32_t off, uint32_t w)
{
    struct dwcmshc_model *m = model;
    uint32_t v = 0, i;

    check_access(m, off);
    run(m);
    if (off != BUF) {
        v = dwcmshc_model_get(m, off, w);
        for (i = 0; i < w; i++) {
            if (off + i == NIS || off + i == NIS + 1u)
                m->nis_seen |= (uint16_t)(0xFFu << 8u * (off + i - NIS));
            if (off + i == EIS || off + i == EIS + 1u)
                m->eis_seen |= (uint16_t)(0xFFu << 8u * (off + i - EIS));
        }
        return v;
    }
    if (m->dstate != D_RXFULL || w != 4u) {
        bad(m, "dwcmshc: the data port is read without a block, or not as a word", m->dstate, w);
        return 0xFFFFFFFFu;
    }
    for (i = 0; i < 4u; i++)
        v |= (uint32_t)m->buf[m->pos + i] << 8u * i;
    m->pos += 4u;
    if (m->pos == 512u)
        buffer_done(m);
    run(m);
    return v;
}

static void model_write(void *model, uint32_t off, uint32_t w, uint32_t v)
{
    struct dwcmshc_model *m = model;
    uint32_t i;

    check_access(m, off);
    run(m);
    if (m->swrst != 0u && off != SWRST && !m->fault.reset_stuck)
        bad(m, "dwcmshc: a write during a software reset", off, v);
    if (off == NIS && w == 4u && ((v & m->nis & ~(uint32_t)m->nis_seen) != 0u || (v >> 16 & m->eis & ~(uint32_t)m->eis_seen) != 0u))
        bad(m, "dwcmshc: a 32-bit write clears status that the driver has not read", v, m->nis | (uint32_t)m->eis << 16);
    if (off == BUF) {
        if (m->dstate != D_TXEMPTY || w != 4u) {
            bad(m, "dwcmshc: the data port is written without room, or not as a word", m->dstate, w);
            return;
        }
        for (i = 0; i < 4u; i++)
            m->buf[m->pos + i] = (uint8_t)(v >> 8u * i);
        m->pos += 4u;
        if (m->pos == 512u)
            buffer_done(m);
    } else {
        for (i = 0; i < w; i++)
            put8(m, off + i, (uint8_t)(v >> 8u * i));
    }
    run(m);
}

static void model_tick(void *model) { run(model); }

/* ---- set-up -----------------------------------------------------------------------------------------------------------
 * 설정 */
void dwcmshc_model_defaults(struct kw_sim_model_cfg *cfg)
{
    memset(cfg->param, 0, sizeof cfg->param);
    cfg->param[DWCMSHC_P_VERSION] = 5;
    cfg->param[DWCMSHC_P_CAPS] = 0x40000000u | KW_BIT(26) | KW_BIT(24) | KW_BIT(21) | KW_BIT(19) | KW_BIT(18) | KW_BIT(7) | 50u;
    cfg->param[DWCMSHC_P_TMCLK] = 50000000;
    cfg->param[DWCMSHC_P_VENDOR] = 0x500;
    cfg->param[DWCMSHC_P_STABLE_US] = 5;
    cfg->param[DWCMSHC_P_CORE_HZ] = 200000000;
}

void dwcmshc_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct dwcmshc_model *m = model;

    memset(m, 0, sizeof *m);
    m->env = env;
    m->card = cfg->link[0];
    m->irq = cfg->irq[0];
    memcpy(m->param, cfg->param, sizeof m->param);
    constants(m);
    /* What the last stage or a power-on may leave: the driver must not count on zeros.
     * 이전 단계나 전원을 켠 직후에 남아 있을 수 있는 값이다. 드라이버는 모두 0이라고 가정하면 안 된다. */
    m->reg[HC1] = 0x02u;
    m->reg[NIE] = 0xFFu;
}

const struct kw_sim_model_ops dwcmshc_model_ops = { model_read, model_write, model_tick };
const struct kw_sim_model_desc dwcmshc_model_desc = {
    "dwcmshc", sizeof(struct dwcmshc_model), &dwcmshc_model_ops, dwcmshc_model_init
};

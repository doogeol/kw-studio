/* kw-bl1 host tests: Synopsys DWC_mshc (SDHCI register set), the registers BL1 uses with their side effects.
 *
 * Interrupt status bits latch only where the status enable register has a 1. After an error the command or data line
 * stays blocked until its line reset. Refused: a command while the line is blocked or the card clock is off, a new
 * divider while the card clock runs, a buffer access without a block, a wrong access size. Also refused: a register
 * access before the clock hook of the chip ran in this start, and a command before the glue hook ran after the last
 * reset of the controller, which clears whatever the hook had set.
 * kw-bl1 호스트 테스트에서 Synopsys DWC_mshc(SDHCI 레지스터 집합)의 BL1용 레지스터와 접근에 따른 동작을 모델링한다. 인터럽트
 * 상태 비트는 상태 활성화 레지스터의 해당 비트가 1일 때만 래치된다. 오류 뒤에는 해당 선을 리셋할 때까지 명령 선이나 데이터
 * 선이 차단된다. 선이 막혀 있거나 카드 클록이 꺼졌을 때 명령 전송, 카드 클록 동작 중 새 분주값 설정, 블록 없이 버퍼 접근,
 * 잘못된 크기로 접근하는 동작을 거부한다. 이번 시작에서 칩의 클록 훅 실행 전 레지스터 접근도 거부한다. 컨트롤러를 리셋하면
 * 연동 훅의 설정이 사라지므로 마지막 리셋 뒤 훅이 실행되기 전의 명령도 거부한다. */
#include "host.h"

#if !KW_DT_HAS_DW_MSHC                  /* a board with this host, or without eMMC / 이 호스트가 있거나 eMMC가 없는 보드 */

enum { BLK = 0x04, ARG = 0x08, XFER_CMD = 0x0C, RESP = 0x10, BUF = 0x20, PRESENT = 0x24, POWER = 0x29, CLOCK = 0x2C,
       TIMEOUT = 0x2E, SWRST = 0x2F, INT_STS = 0x30, INT_STS_EN = 0x34, INT_SIG_EN = 0x38 };
enum { I_CMD = 0x0001, I_XFER = 0x0002, I_WRDY = 0x0010, I_RRDY = 0x0020, I_ERR = 0x8000 };
#define E_CMD_TMO  0x00010000u
#define E_CMD_CRC  0x00020000u
#define E_CMD_END  0x00040000u
#define E_DAT_TMO  0x00100000u
#define E_DAT_CRC  0x00200000u
#define E_DAT_END  0x00400000u

const int emmc_host_is_dw = 0;
static int clocked, glued;              /* which hooks of the chip ran / 실행된 칩 훅 */
static struct {
    uint32_t blk, arg, resp, sts, en, clock, power, timeout, reset, reset_in, stable_in;
    uint32_t cmd_in, cmd_bits;          /* accesses until the end of a command is seen, and what it sets then
                                         * 명령이 끝났음을 확인할 때까지의 접근 횟수와 그때 설정되는 값 */
    int cmd_stuck, dat_stuck;           /* an error: the line waits for its reset / 오류가 나서 선이 리셋을 기다린다. */
    int busy;                           /* transfer complete comes when DAT0 is let go / DAT0을 놓으면 전송 완료가 온다. */
    int dir;                            /* 1 a block to read in buf, 2 a block to fill
                                         * 1이면 buf에 읽을 블록이 있고 2이면 채울 블록이 있다. */
    uint32_t pos, buf[128];
    double clock_since;
} h;

void host_model_start(void)
{
    memset(&h, 0, sizeof(h));
    clocked = glued = 0;
    h.power = KW_DT_EMMC0_PWR;
    h.clock = 7;
    h.en = 0x007F0033u;
    h.sts = I_XFER | I_RRDY;
    h.dat_stuck = 1;
}

void t_emmc_clock_on(void)
{
    clocked = 1;
    emmc_set_up();
}

void t_emmc_glue(void)
{
    CHECK(clocked && !h.reset, "DWC_mshc: soc_emmc_glue() before the clock or during the reset");
    glued = 1;
}

static void latch(uint32_t bits)
{
    h.sts |= bits & h.en;
    if (h.sts & 0xFFFF0000u)
        h.sts |= I_ERR;
}

static uint32_t divider(void)
{
    return (h.clock >> 8 & 0xFFu) | (h.clock >> 6 & 3u) << 8;
}

/* Index, answer type (1 long, 2 short, 3 busy), CRC 0x08, index 0x10, data 0x20, and the transfer mode.
 * 인덱스, 응답 유형(1은 긴 응답, 2는 짧은 응답, 3은 busy), CRC 0x08, 인덱스 0x10, 데이터 0x20, 전송 모드 */
static uint32_t expected_word(uint32_t idx)
{
    switch (idx) {
    case 0: return 0;
    case 1: return 0x0102u << 16;
    case 2: return 0x0209u << 16;
    case 6: return 0x061Bu << 16;
    case 17: return 0x113Au << 16 | 0x10;
    case 24: return 0x183Au << 16;
    case 25: return 0x193Au << 16 | 0x22;
    default: return (idx << 8 | 0x1A) << 16;
    }
}

static void command(uint32_t w)
{
    uint32_t idx = w >> 24 & 0x3Fu;
    int answer;

    CHECK((h.clock & 5u) == 5u && h.power == KW_DT_EMMC0_PWR, "CMD%u without card clock or supply", idx);
    CHECK(glued, "CMD%u without soc_emmc_glue() after the controller reset", idx);
    CHECK(h.timeout == 0x0E, "CMD%u: data time-out %X", idx, h.timeout);
    CHECK(!h.cmd_in && !h.cmd_stuck, "CMD%u while the command line is blocked", idx);
    CHECK(!(w & 0x00200000u) || (!h.dir && !h.dat_stuck && !h.busy && h.blk == 0x00010200u),
          "CMD%u: data line blocked or block size wrong", idx);
    CHECK(w == expected_word(idx), "CMD%u: command word %08X", idx, w);
    answer = emmc_cmd(idx, h.arg, &h.resp, (divider() == KW_DT_EMMC0_DIV_ID ? EMMC_SLOW : 0) |
                      (divider() == KW_DT_EMMC0_DIV_XFER ? EMMC_FAST : 0) |
                      (now_ms() - h.clock_since >= 0.185 ? EMMC_74CLK : 0));       /* 74 clocks of 400 kHz / 400 kHz 클록 74회 */
    h.cmd_in = 5;
    if ((w & 0x00030000u) && !answer) {
        h.cmd_bits = E_CMD_TMO;
        h.cmd_stuck = 1;
        return;
    }
    h.cmd_bits = I_CMD;
    h.pos = 0;
    if ((w & 0x00030000u) && emmc_bad_answer((w & 0x00080000u) != 0)) {
        h.cmd_bits = emmc_k.bad_answer_kind ? E_CMD_END : E_CMD_CRC;
        h.cmd_stuck = 1;
        h.dat_stuck = (w & 0x00200000u) != 0;
        return;
    }
    if (idx == 6)
        h.busy = 1;
    if (idx == 17) {
        switch (emmc_block_out((uint8_t *)h.buf)) {
        case 0:
            h.dir = 1;
            h.cmd_bits |= I_RRDY;
            break;
        case 1:
            h.cmd_bits |= E_DAT_CRC;
            h.dat_stuck = 1;
            break;
        case 2:
            h.cmd_bits |= E_DAT_TMO;
            h.dat_stuck = 1;
            break;
        default:                                /* this host has one bit for both
                                                 * 이 호스트는 두 경우에 같은 비트 하나를 쓴다. */
            h.cmd_bits |= E_DAT_END;
            h.dat_stuck = 1;
        }
    } else if (w & 0x00200000u) {
        h.dir = 2;
        h.cmd_bits |= I_WRDY;
    }
}

static void step(void)
{
    if ((h.clock & 5u) == 5u)
        emmc_clock();
    if (h.stable_in && !--h.stable_in)
        h.clock |= 2u;
    if (h.reset_in && !--h.reset_in)
        h.reset = 0;
    if (h.cmd_in && !--h.cmd_in)
        latch(h.cmd_bits);
    if (h.busy && !h.cmd_in && !emmc_dat0_low()) {
        h.busy = 0;
        latch(I_XFER);
    }
}

uint32_t host_model_rd(uint32_t off, uint32_t size)
{
    uint32_t v;

    if (emmc_host_dead())
        return 0;
    step();
    CHECK(clocked, "DWC_mshc: register %X read before soc_emmc_clock_on()", off);
    CHECK(size == (off == SWRST ? 1u : off == CLOCK ? 2u : 4u), "DWC_mshc: %u byte read of %X", size, off);
    switch (off) {
    case RESP:
        return h.resp;
    case PRESENT:
        return (h.cmd_in || h.cmd_stuck ? 1u : 0) | (h.dir || h.dat_stuck || h.busy ? 2u : 0) |
            (emmc_dat0_low() ? 0 : 0x00100000u);
    case CLOCK:
        return h.clock;
    case SWRST:
        return h.reset;
    case INT_STS:
        return h.sts;
    case BUF:
        if (h.dir != 1) {
            t_fail("DWC_mshc: buffer read without a block");
            return 0;
        }
        v = h.buf[h.pos++];
        if (h.pos == 128) {
            h.dir = 0;
            latch(I_XFER);
        }
        return v;
    default:
        t_fail("DWC_mshc: BL1 has no reason to read register %X", off);
        return 0;
    }
}

static void line_reset(uint32_t v)
{
    if (v & 1u) {
        memset(&h, 0, sizeof(h));
        glued = 0;
    }
    if (v & 2u)
        h.cmd_in = 0, h.cmd_stuck = 0;
    if (v & 4u)
        h.dir = h.busy = h.dat_stuck = 0;
    h.reset = v;
    h.reset_in = 10;
}

void host_model_wr(uint32_t off, uint32_t size, uint32_t v)
{
    uint32_t right = off == SWRST || off == POWER || off == TIMEOUT ? 1u : off == CLOCK ? 2u : 4u;

    if (emmc_host_dead())
        return;
    step();
    CHECK(clocked, "DWC_mshc: register %X written before soc_emmc_clock_on()", off);
    CHECK(size == right, "DWC_mshc: %u byte write of %X", size, off);
    CHECK(!h.reset, "DWC_mshc: register %X written during a reset", off);
    switch (off) {
    case BLK:
        h.blk = v;
        return;
    case ARG:
        CHECK(!h.cmd_in, "DWC_mshc: argument written while a command runs");
        h.arg = v;
        return;
    case XFER_CMD:
        command(v);
        return;
    case BUF:
        if (h.dir != 2) {
            t_fail("DWC_mshc: buffer written without a block");
            return;
        }
        h.buf[h.pos++] = v;
        if (h.pos == 128) {
            h.dir = 0;
            if (emmc_block_in((const uint8_t *)h.buf)) {
                h.busy = 1;
            } else {
                h.dat_stuck = 1;
                latch(E_DAT_CRC);
            }
        }
        return;
    case POWER:
        h.power = v;
        return;
    case TIMEOUT:
        h.timeout = v;
        return;
    case INT_SIG_EN:
        CHECK(!v, "DWC_mshc: interrupts %X enabled", v);
        return;
    case CLOCK:
        CHECK(!(h.clock & 4u) || !(v & 4u) || ((v ^ h.clock) & 0xFFC0u) == 0, "DWC_mshc: new divider while the card clock runs");
        CHECK(!(h.clock & 4u) || (v & 4u) || v == (h.clock & ~4u), "DWC_mshc: the card clock is stopped together with its source");
        CHECK(!(v & 4u) || (h.clock & 2u), "DWC_mshc: card clock on before the internal clock is stable");
        if ((v & 4u) && !(h.clock & 4u))
            h.clock_since = now_ms();
        h.stable_in = (v & 1u) && !(v & 2u) ? 20 : 0;
        h.clock = v;
        return;
    case SWRST:
        line_reset(v);
        return;
    case INT_STS:
        h.sts &= ~v;                            /* write 1 to clear / 1을 쓰면 지워진다. */
        if (!(h.sts & 0xFFFF0000u))
            h.sts &= ~(uint32_t)I_ERR;
        else
            h.sts |= I_ERR;
        return;
    case INT_STS_EN:
        h.en = v;
        return;
    default:
        t_fail("DWC_mshc: BL1 has no reason to write register %X", off);
    }
}
#endif

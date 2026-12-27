/* kw-bl1 host tests: Synopsys DW MSHC (legacy IP), the registers BL1 uses with their side effects.
 *
 * The controller works while BL1 polls: every register access lets some card clocks pass, if the card clock runs. A
 * command is taken a few accesses after its start bit was written; a clock change needs a command of its own. Refused,
 * because the databook forbids it: writing a register of the command path while a command waits, a new divider while
 * the card clock runs, reading an empty FIFO, writing a full one, a register during the controller reset. Also refused:
 * a register access before the clock hook of the chip ran in this start, and a command while a set-up register still
 * holds what the ROM left there.
 * kw-bl1 호스트 테스트에서 Synopsys DW MSHC(기존 IP)의 BL1용 레지스터와 접근에 따른 동작을 모델링한다. BL1이 폴링하는 동안
 * 컨트롤러가 동작한다. 카드 클록이 켜져 있으면 레지스터에 접근할 때마다 카드 클록 몇 회가 지난다. 명령은 시작 비트를 쓰고 몇
 * 번 접근한 뒤 받아들이며 클록 변경에는 별도 명령이 필요하다. 데이터북에 따라 명령 대기 중 명령 경로 레지스터 쓰기, 카드 클록
 * 동작 중 새 분주값 설정, 빈 FIFO 읽기, 가득 찬 FIFO 쓰기, 컨트롤러 리셋 중 레지스터 접근을 거부한다. 이번 시작에서 칩의 클록
 * 훅이 실행되기 전의 레지스터 접근과 설정 레지스터에 ROM이 남긴 값이 아직 있을 때의 명령도 거부한다. */
#include "host.h"

#if KW_DT_HAS_DW_MSHC                   /* a board with this host / 이 호스트가 있는 보드 */

enum { CTRL = 0x00, PWREN = 0x04, CLKDIV = 0x08, CLKSRC = 0x0C, CLKENA = 0x10, TMOUT = 0x14, CTYPE = 0x18, BLKSIZ = 0x1C,
       BYTCNT = 0x20, INTMASK = 0x24, CMDARG = 0x28, CMD = 0x2C, RESP0 = 0x30, RINTSTS = 0x44, STATUS = 0x48 };
enum { RE = 0x0002, CD = 0x0004, DTO = 0x0008, RCRC = 0x0040, DCRC = 0x0080, RTO = 0x0100, DRTO = 0x0200, HLE = 0x1000,
       SBE = 0x2000, EBE = 0x8000 };
#define START     0x80000000u
#define UPD_CLK   0x00200000u
#define INIT      0x00008000u
#define WAIT_PRV  0x00002000u
#define DEPTH     32u                   /* words of the FIFO / FIFO의 워드 수 */
#define HLE_DONE  0xFFFFFFFFu            /* no command has this number: the knob acts once
                                          * 이 번호의 명령은 없으므로 설정이 한 번만 작용한다. */

const int emmc_host_is_dw = 1;
static int clocked;                     /* the block has its clock: the hook of the chip ran
                                         * 칩의 훅이 실행되어 블록에 클록이 들어온다. */
static struct {
    uint32_t reg[0x50 / 4];
    uint32_t fifo[DEPTH], head, level;
    uint32_t start_in, reset_in;        /* accesses until the command is taken, until the reset ends
                                         * 명령이 받아들여질 때까지와 리셋이 끝날 때까지의 접근 횟수 */
    int clock, dir, end;                /* card clock runs; 0 no data, 1 from the device, 2 to it; how the block ends
                                         * 카드 클록 동작 여부, 데이터 방향(0은 없음, 1은 장치에서 받기, 2는 장치로 보내기),
                                         * 블록 종료 방식 */
    uint32_t moved;                     /* words between FIFO and device / FIFO와 장치 사이의 워드 수 */
    uint32_t block[128];
} h;

void host_model_start(void)
{
    memset(&h, 0, sizeof(h));
    clocked = 0;
    h.reg[PWREN / 4] = 1;
    h.reg[CLKENA / 4] = 1;
    h.reg[CLKSRC / 4] = 2;              /* the controller reset leaves these as they are
                                         * 컨트롤러를 리셋해도 이 값들은 그대로 남는다. */
    h.reg[TMOUT / 4] = 0x40;
    h.reg[CTYPE / 4] = 1;
    h.reg[BLKSIZ / 4] = 8;
    h.reg[BYTCNT / 4] = 64;
    h.reg[INTMASK / 4] = CD | DTO;
    h.clock = 1;
    h.reg[RINTSTS / 4] = CD | DTO | DCRC;
    h.level = 3;                        /* three stale words / 이전에 남은 워드 세 개 */
}

void t_emmc_clock_on(void)
{
    clocked = 1;
    emmc_set_up();
}

void t_emmc_glue(void)
{
    t_fail("the glue hook belongs to the DWC_mshc");
}

static void push(uint32_t v)
{
    h.fifo[(h.head + h.level++) % DEPTH] = v;
}

static uint32_t pop(void)
{
    uint32_t v = h.fifo[h.head];

    h.head = (h.head + 1) % DEPTH;
    h.level--;
    return v;
}

static uint32_t expected_flags(uint32_t idx)    /* answer 0x40, long 0x80, CRC 0x100, data 0x200, write 0x400
                                                 * 응답 0x40, 긴 응답 0x80, CRC 0x100, 데이터 0x200, 쓰기 0x400 */
{
    switch (idx) {
    case 0: return 0;
    case 1: return 0x40;                        /* R3 carries no CRC / R3에는 CRC가 없다. */
    case 2: return 0x1C0;
    case 17: return 0x340;
    case 24: case 25: return 0x740;
    default: return 0x140;
    }
}

static void take(void)
{
    uint32_t c = h.reg[CMD / 4], idx = c & 0x3Fu, resp;
    int answer;

    h.reg[CMD / 4] &= ~START;
    if (c & UPD_CLK) {
        h.clock = (int)(h.reg[CLKENA / 4] & 1u);
        return;                                 /* no "command done" for this one / 이 명령에는 "명령 완료"가 오지 않는다. */
    }
    if (emmc_seen.cmds + 1 == emmc_k.hle_at) {
        emmc_k.hle_at = HLE_DONE;
        h.reg[RINTSTS / 4] |= HLE;
        return;
    }
    CHECK(h.clock && (h.reg[PWREN / 4] & 1u), "CMD%u without card clock or supply", idx);
    CHECK(!h.reg[CLKSRC / 4] && h.reg[TMOUT / 4] == 0xFFFFFFFFu && !h.reg[INTMASK / 4],
          "CMD%u: clock source %X, time-out %X, interrupts %X", idx, h.reg[CLKSRC / 4], h.reg[TMOUT / 4], h.reg[INTMASK / 4]);
    CHECK((c & 0x7C0u) == expected_flags(idx), "CMD%u: command word %08X", idx, c);
    CHECK(!h.dir, "CMD%u during a data transfer", idx);
    CHECK(!(c & 0x200u) || (h.reg[BLKSIZ / 4] == 512 && h.reg[BYTCNT / 4] == 512 && !h.reg[CTYPE / 4] && !h.level),
          "CMD%u: block size, byte count, bus width or FIFO not set up", idx);
    answer = emmc_cmd(idx, h.reg[CMDARG / 4], &resp, (h.reg[CLKDIV / 4] == KW_DT_EMMC0_DIV_ID ? EMMC_SLOW : 0) |
                      (h.reg[CLKDIV / 4] == KW_DT_EMMC0_DIV_XFER ? EMMC_FAST : 0) | (c & INIT ? EMMC_74CLK : 0));
    h.reg[RINTSTS / 4] |= CD;
    if ((c & 0x40u) && !answer) {
        h.reg[RINTSTS / 4] |= RTO;
        return;
    }
    h.reg[RESP0 / 4] = resp;
    if ((c & 0x40u) && emmc_bad_answer((c & 0x100u) != 0))
        h.reg[RINTSTS / 4] |= emmc_k.bad_answer_kind ? RE : RCRC;       /* the data phase goes on all the same
             * 그래도 데이터 단계는 계속된다. */
    if (idx == 17) {
        h.end = emmc_block_out((uint8_t *)h.block);
        h.moved = 0;
        h.dir = 1;
        if (h.end == 2) {
            h.dir = 0;
            h.reg[RINTSTS / 4] |= DRTO;
        }
    } else if (c & 0x200u) {
        h.moved = 0;
        h.dir = 2;
    }
}

static void step(void)
{
    int i;

    if (h.clock)
        emmc_clock();
    if (h.reset_in && !--h.reset_in)
        h.reg[CTRL / 4] &= ~7u;
    if (h.start_in && !((h.reg[CMD / 4] & WAIT_PRV) && emmc_dat0_low()) && !--h.start_in)
        take();
    for (i = 0; h.dir && h.clock && i < 8; i++) {
        if (h.dir == 1 && h.level < DEPTH) {    /* a full FIFO stops the card clock / FIFO가 가득 차면 카드 클록이 멈춘다. */
            push(h.block[h.moved++]);
            if (h.moved == 128) {
                h.dir = 0;
                h.reg[RINTSTS / 4] |= DTO | (h.end == 1 ? DCRC : h.end == 3 ? SBE : h.end == 4 ? EBE : 0);
            }
        } else if (h.dir == 2 && h.level) {
            h.block[h.moved++] = pop();
            if (h.moved == 128) {
                h.dir = 0;
                h.reg[RINTSTS / 4] |= emmc_block_in((const uint8_t *)h.block) ? DTO : DCRC | DTO;
            }
        }
    }
}

uint32_t host_model_rd(uint32_t off, uint32_t size)
{
    if (emmc_host_dead())
        return 0;
    step();
    CHECK(clocked, "DW MSHC: register %X read before soc_emmc_clock_on()", off);
    CHECK(size == 4, "DW MSHC: %u byte access", size);
    if (off == KW_DT_EMMC0_FIFO) {
        if (!h.level) {
            t_fail("DW MSHC: read of an empty FIFO");
            return 0;
        }
        return pop();
    }
    if (off == STATUS)
        return h.level << 17 | (emmc_dat0_low() ? 0x200u : 0) | (h.level == DEPTH ? 8u : 0) | (h.level ? 0 : 4u);
    if (off == CTRL || off == CMD || off == RINTSTS || off == RESP0)
        return h.reg[off / 4];
    t_fail("DW MSHC: BL1 has no reason to read register %X", off);
    return 0;
}

void host_model_wr(uint32_t off, uint32_t size, uint32_t v)
{
    if (emmc_host_dead())
        return;
    step();
    CHECK(clocked, "DW MSHC: register %X written before soc_emmc_clock_on()", off);
    CHECK(size == 4, "DW MSHC: %u byte access", size);
    CHECK(!h.reset_in, "DW MSHC: register %X written during the controller reset", off);
    switch (off) {
    case KW_DT_EMMC0_FIFO:
        if (h.level == DEPTH || h.dir != 2 || h.moved + h.level >= 128)
            t_fail("DW MSHC: FIFO written when it is full or nothing is to be sent");
        else
            push(v);
        return;
    case CTRL:
        h.reg[CTRL / 4] = v;
        h.reset_in = v & 7u ? 10 : 0;
        if (v & 1u) {
            h.clock = h.dir = 0;
            h.start_in = 0;
            h.reg[CLKENA / 4] = h.reg[CMD / 4] = 0;
        }
        if (v & 2u)
            h.level = 0;
        return;
    case RINTSTS:
        h.reg[off / 4] &= ~v;                   /* write 1 to clear / 1을 쓰면 지워진다. */
        return;
    case CLKDIV:
    case CLKSRC:
        CHECK(!h.clock, "DW MSHC: divider written while the card clock runs");
        /* fall through */
    case CLKENA:
    case TMOUT:
    case CTYPE:
    case BLKSIZ:
    case BYTCNT:
    case CMDARG:
    case CMD:
        CHECK(!h.start_in, "DW MSHC: register %X written while a command waits (locked)", off);
        h.reg[off / 4] = v;
        if (off == CMD && (v & START))
            h.start_in = 5;
        return;
    case PWREN:
    case INTMASK:
        h.reg[off / 4] = v;
        return;
    default:
        t_fail("DW MSHC: BL1 has no reason to write register %X", off);
    }
}
#endif

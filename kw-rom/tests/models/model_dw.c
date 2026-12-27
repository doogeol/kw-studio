/* Host tests: Synopsys DW MSHC as drivers/mmc/dw_mshc.c uses it, with the side effects a driver can stumble over:
 *   - the controller reset bits clear themselves after a while; a reset cancels everything and stops the card clock;
 *   - CLKENA and CLKDIV count only after an "update clock" command took them over; a divider that changes while the card
 *     clock runs is a failure of the test: the clock may glitch;
 *   - a register that the driver relies on must have been written since the reset of the SoC: another stage may have left
 *     something else there;
 *   - a command with the bit "wait for previous data" is not taken while DAT0 is low; until a command is taken (start
 *     bit) the registers are locked, a write to them is a failure of the test;
 *   - the FIFO fills word by word at the speed of the card clock and stops that clock when it is full; reading it while
 *     it is empty is a failure of the test.
 * 호스트 테스트에서 drivers/mmc/dw_mshc.c가 쓰는 Synopsys DW MSHC와 드라이버가 놓치기 쉬운 동작을 모델링한다. 컨트롤러 리셋
 * 비트는 잠시 뒤 자동으로 지워진다. 리셋하면 모든 동작을 취소하고 카드 클럭을 멈춘다. CLKENA와 CLKDIV는 "update clock" 명령이
 * 적용한 뒤에만 유효하다. 카드 클럭이 동작할 때 분주기를 바꾸면 클럭에 글리치가 생길 수 있어 테스트가 실패한다. 앞 단계에서
 * 다른 값이 남았을 수 있으므로 드라이버가 의존하는 레지스터는 SoC 리셋 뒤에 한 번 이상 써야 한다. DAT0이 낮을 때는 "wait for
 * previous data" 비트가 있는 명령을 받지 않는다. 명령을 받아들일 때까지(시작 비트) 레지스터가 잠기며 거기에 쓰면 테스트가
 * 실패한다. FIFO는 카드 클럭 속도로 한 워드씩 채워지고 가득 차면 카드 클럭을 멈춘다. 비어 있을 때 읽으면 테스트가 실패한다. */
#include "harness.h"

enum { CTRL = 0x00, PWREN = 0x04, CLKDIV = 0x08, CLKSRC = 0x0C, CLKENA = 0x10, TMOUT = 0x14, CTYPE = 0x18, BLKSIZ = 0x1C, BYTCNT = 0x20,
       INTMASK = 0x24, CMDARG = 0x28, CMD = 0x2C, RESP0 = 0x30, RINTSTS = 0x44, STATUS = 0x48 };
#define START     (1u << 31)
#define HOLD      (1u << 29)
#define UPD_CLK   (1u << 21)
#define INIT_CLKS (1u << 15)
#define WAIT_PRV  (1u << 13)
#define HAS_DATA  (1u << 9)
#define CHECK_CRC (1u << 8)
#define ANSWER    (1u << 6)
enum { I_RE = 1 << 1, I_CD = 1 << 2, I_DTO = 1 << 3, I_RXDR = 1 << 5, I_RCRC = 1 << 6, I_DCRC = 1 << 7, I_RTO = 1 << 8,
       I_HLE = 1 << 12 };
#define NEEDED     (1u << CLKDIV / 4 | 1u << CLKSRC / 4 | 1u << CLKENA / 4 | 1u << TMOUT / 4 | 1u << CTYPE / 4 | \
                    1u << BLKSIZ / 4 | 1u << BYTCNT / 4 | 1u << INTMASK / 4)
#define TAKE_TIME  20u                  /* cycles until a command is taken / 명령을 받을 때까지의 사이클 수 */
#define RESET_TIME US(20)

struct host host;
static uint32_t reg[0x80 / 4], raw_int, fifo[128], fifo_n, sent, clk, late_int, taken, written, divider;
static uint64_t reset_end, take_at, done_at, word_at;
static int running, receiving, works, was_reset;

void emmc_model_reset(void)
{
    memset(reg, 0, sizeof(reg));
    raw_int = fifo_n = sent = clk = late_int = taken = written = divider = 0;
    reset_end = take_at = done_at = word_at = 0;
    running = receiving = was_reset = 0;
    works = !host.reset_twice;
}

static uint64_t bits(uint32_t n)                /* time of n card clocks / 카드 클럭 n번의 시간 */
{
    return (uint64_t)n * KW_DT_RESET_HZ / clk;
}

static void take(void)                          /* the start bit goes, the command is on its way
                                                 * 시작 비트가 지워지고 명령이 전송 중이다 */
{
    uint32_t c = reg[CMD / 4], resp = 0, idx = c & 63u;
    int a;

    if (!works)                                 /* erratum: the controller is dead until it was reset twice
                                                 * 정오표에 따라 리셋을 두 번 해야 컨트롤러가 동작한다 */
        return;
    reg[CMD / 4] &= ~START;
    if (c & UPD_CLK) {
        CHECK(!clk || reg[CLKDIV / 4] == divider, "the divider changes from %u to %u while the card clock runs", divider,
              reg[CLKDIV / 4]);
        divider = reg[CLKDIV / 4];
        clk = !(reg[CLKENA / 4] & 1u) || host.clock_stuck ? 0 :
              reg[CLKDIV / 4] ? CARD_INPUT_HZ / (2 * reg[CLKDIV / 4]) : CARD_INPUT_HZ;
        card_clock(clk);
        return;
    }
    if (++taken == host.hle_at) {
        raw_int |= I_HLE;
        card_missed();
        return;
    }
    CHECK(!(NEEDED & ~written), "CMD%u, but these registers were never written (bit = offset / 4): %x", idx,
          NEEDED & ~written);
    CHECK(reg[TMOUT / 4] == 0xFFFFFFFFu, "time-outs %08x are not the longest ones", reg[TMOUT / 4]);
    CHECK(c & HOLD, "CMD%u without the hold register", idx);
    a = card_command(idx, reg[CMDARG / 4], &resp);
    CHECK((a == NO_ANSWER_DUE) == !(c & ANSWER) || a == SILENT, "CMD%u: the answer bit of the command word is wrong", idx);
    late_int = I_CD;
    if (a == SILENT)
        late_int |= I_RTO;
    if (a == GARBLED)
        late_int |= c & CHECK_CRC ? I_RCRC : I_RE;
    reg[RESP0 / 4] = resp;
    running = 1;
    done_at = now + (clk ? bits((c & INIT_CLKS ? 80 : 0) + (a == NO_ANSWER_DUE ? 56 : 112)) : US(100));
    receiving = 0;
    if (card_block()) {
        CHECK((c & HAS_DATA) && reg[BLKSIZ / 4] == 512 && reg[BYTCNT / 4] == 512, "CMD17 without a data phase of 512 bytes");
        receiving = 1;
        sent = 0;
        word_at = done_at + bits(32);
    }
}

static void receive(void)
{
    int bad = card_block_bad();
    uint32_t end = bad == BAD_SILENT ? 0 : bad == BAD_SHORT ? 64 : 128;

    while (receiving && now >= word_at && sent < end) {
        if (fifo_n >= host.fifo_depth) {        /* full: the controller holds the card clock
                                                 * 가득 차서 컨트롤러가 카드 클럭을 멈춘다 */
            word_at = now + bits(32);
            return;
        }
        memcpy(&fifo[fifo_n++], card_block() + 4 * sent++, 4);
        raw_int |= I_RXDR;
        word_at += bits(32);
    }
    if (receiving && sent == 128 && now >= word_at) {
        receiving = 0;
        raw_int |= I_DTO | (bad == BAD_CRC ? I_DCRC : 0);
        card_block_sent();
    }
}

static void work(void)
{
    if (!host.reset_stuck && now >= reset_end)
        reg[CTRL / 4] &= ~7u;
    if ((reg[CMD / 4] & START) && now >= take_at && !((reg[CMD / 4] & WAIT_PRV) && card_dat0_low()))
        take();
    if (running && now >= done_at) {
        running = 0;
        raw_int |= late_int;
    }
    if (receiving)
        receive();
}

uint32_t emmc_rd(uint32_t off, uint32_t size)
{
    uint32_t w;

    CHECK(size == 4, "register %03x read with size %u", off, size);
    work();
    if (off == KW_DT_EMMC0_FIFO) {
        if (!fifo_n) {
            t_fail("FIFO read while it is empty");
            return 0;
        }
        w = fifo[0];
        memmove(fifo, fifo + 1, 4 * --fifo_n);
        return w;
    }
    if (off == RINTSTS)
        return raw_int;
    if (off == STATUS)
        return fifo_n << 17 | (card_dat0_low() ? 1u << 9 : 0u) | (fifo_n ? 0u : 1u << 2);
    CHECK(off < sizeof(reg), "register %03x read", off);
    return reg[off / 4 % COUNT(reg)];
}

void emmc_wr(uint32_t off, uint32_t size, uint32_t v)
{
    CHECK(size == 4, "register %03x written with size %u", off, size);
    work();
    CHECK(off < sizeof(reg) && off != STATUS && off != RESP0 && off != 0x4C, "write to register %03x", off);
    CHECK(off != 0x4C, "FIFOTH is written: a later stage reads the depth of the FIFO from its reset value");
    off %= sizeof(reg);
    if (off == RINTSTS) {
        raw_int &= ~v;
        return;
    }
    if (off == CTRL && (v & 7u)) {
        CHECK((v & 7u) == 7u, "only a part of the controller is reset");
        works = !host.reset_twice || was_reset;
        was_reset = 1;
        reset_end = now + RESET_TIME;
        reg[CTRL / 4] = v;
        reg[CMD / 4] = 0;
        raw_int = fifo_n = late_int = 0;
        running = receiving = 0;
        clk = 0;
        card_clock(0);
        return;
    }
    was_reset = 0;
    CHECK(!(reg[CTRL / 4] & 7u) || host.reset_stuck, "register %03x written during the reset of the controller", off);
    if (off == PWREN)
        card_supply(v & 1u);
    else if ((reg[CMD / 4] & START) && off >= CLKDIV && off <= CMD && off != INTMASK && card.stuck_busy != 2)
        t_fail("register %03x is locked: the last command was not taken yet", off);
    CHECK(off != CTYPE || !v, "more than one data line");
    CHECK(off != CLKSRC || !v, "clock source %u", v);
    if (off == CMD && (v & START)) {
        CHECK(!running || (v & UPD_CLK), "command %08x while another one is running", v);
        CHECK(!(reg[CMD / 4] & START) || card.stuck_busy == 2, "command %08x before the last one was taken", v);
        take_at = now + TAKE_TIME;
    }
    reg[off / 4] = v;
    written |= 1u << off / 4;
}

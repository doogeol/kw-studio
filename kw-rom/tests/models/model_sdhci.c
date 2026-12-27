/* Host tests: Synopsys DWC_mshc (SDHCI register set) as drivers/mmc/dwcmshc.c uses it, with the side effects a driver can
 * stumble over:
 *   - no status bit latches before the status enable register allows it;
 *   - the software reset bits clear themselves after a while; "all" also clears clock, power and the enables;
 *   - while a command is on its way, and after a failed one until the CMD line was reset, "command inhibit" is set; the
 *     same for data. A write to the command registers then is a failure of the test;
 *   - card power and card clock stay off while card detect says "no card";
 *   - the divider may change only while the card clock is off;
 *   - data that does not come, and a device that stays busy, end in a data time-out after 2^(13 + n) periods of a 1 MHz
 *     time-out clock, n = register 0x2E, which "reset all" sets to 0: 8 ms;
 *   - the buffer is ready once for each block; reading it when it is empty is a failure of the test.
 * 호스트 테스트에서 drivers/mmc/dwcmshc.c가 쓰는 Synopsys DWC_mshc(SDHCI 레지스터 세트)와 드라이버가 놓치기 쉬운 동작을
 * 모델링한다. 상태 활성화 레지스터가 허용하기 전에는 어떤 상태 비트도 래치되지 않는다. 소프트웨어 리셋 비트는 잠시 뒤 자동으로
 * 지워진다. "all"이면 클럭, 전원과 활성화 설정도 지운다. 명령 전송 중이거나 명령 실패 뒤 CMD 라인을 리셋하기 전까지는 "command
 * inhibit"가 설정된다. 데이터도 마찬가지다. 이때 명령 레지스터에 쓰면 테스트가 실패한다. 카드 감지 결과가 "no card"이면 카드
 * 전원과 카드 클럭은 계속 꺼져 있다. 분주기는 카드 클럭이 꺼져 있을 때만 바꿀 수 있다. 데이터가 오지 않거나 장치가 계속
 * busy이면 1 MHz 타임아웃 클럭의 2^(13 + n)주기 뒤에 데이터 타임아웃이 발생한다. n은 레지스터 0x2E 값이며 "reset all"이 0으로
 * 설정하면 8 ms다. 버퍼는 블록당 한 번 준비된다. 비어 있을 때 읽으면 테스트가 실패한다. */
#include "harness.h"

enum { BLK = 0x04, ARG = 0x08, XFER_CMD = 0x0C, RESP = 0x10, BUF = 0x20, PRESENT = 0x24, HOST_CTRL = 0x28, POWER = 0x29,
       CLOCK = 0x2C, TIMEOUT = 0x2E, SWRST = 0x2F, INT_STS = 0x30, INT_STS_EN = 0x34, INT_SIG_EN = 0x38 };
enum { S_CMD = 1 << 0, S_XFER = 1 << 1, S_RRDY = 1 << 5, S_ERR = 1 << 15 };
enum { E_CMD_TIMEOUT = 1 << 0, E_CMD_CRC = 1 << 1, E_CMD_END = 1 << 2, E_DATA_TIMEOUT = 1 << 4,
       E_DATA_CRC = 1 << 5 };
#define RESET_TIME US(20)
#define CLOCK_TIME US(50)

struct host host;
static uint32_t st, en, clock_reg, power, host_ctrl, blk, arg, rst, late, late_err, hz, left, resp0, timeout;
static uint64_t reset_end, stable_at, done_at, block_at;
static int running, receiving, busy, cmd_stuck, dat_stuck, works, was_reset;

static void clear_all(void)
{
    st = en = clock_reg = power = host_ctrl = blk = arg = late = late_err = hz = left = resp0 = timeout = 0;
    running = receiving = busy = cmd_stuck = dat_stuck = 0;
}

void emmc_model_reset(void)
{
    clear_all();
    rst = 0;
    reset_end = stable_at = done_at = block_at = 0;
    was_reset = 0;
    works = !host.reset_twice;
}

static int present(void)
{
    return !host.card_detect_open || (host_ctrl & 0xC0u) == 0xC0u;
}

static void latch(uint32_t normal, uint32_t error)
{
    st |= (normal & en) | (error << 16 & en);
    if (st >> 16)
        st |= S_ERR;
}

static void set_clock(void)
{
    uint32_t div = clock_reg >> 8 & 0xFFu, was = hz;

    div |= (clock_reg >> 6 & 3u) << 8;
    hz = (clock_reg & 7u) == 7u && (power & 1u) ? div ? CARD_INPUT_HZ / (2 * div) : CARD_INPUT_HZ : 0;
    if (hz != was)
        card_clock(hz);
}

static uint64_t bits(uint32_t n)                /* time of n card clocks / 카드 클럭 n번의 시간 */
{
    return (uint64_t)n * KW_DT_RESET_HZ / hz;
}

static void command(uint32_t c)
{
    uint32_t idx = c >> 24 & 63u, kind = c >> 16 & 3u, flags = c >> 16 & 0xFFu;
    int a;

    CHECK(!running && !cmd_stuck, "CMD%u while the command line is not free", idx);
    CHECK(!((flags & 0x20u) || kind == 3) || (!receiving && !busy && !dat_stuck), "CMD%u while the data line is not free", idx);
    CHECK(en & S_CMD, "CMD%u with status bits disabled: its end cannot be seen", idx);
    late = S_CMD;
    late_err = 0;
    a = works ? card_command(idx, arg, &resp0) : SILENT;
    CHECK((a == NO_ANSWER_DUE) == !kind || a == SILENT, "CMD%u: the answer type of the command word is wrong", idx);
    if (a == SILENT && kind)
        late_err = E_CMD_TIMEOUT;
    if (a == GARBLED)
        late_err = flags & 0x08u ? E_CMD_CRC : E_CMD_END;
    if (late_err)
        late = 0;
    running = 1;
    done_at = now + (hz ? bits(kind ? 112 : 56) : US(100));
    busy = kind == 3;
    left = 0;
    if (card_block()) {
        CHECK((flags & 0x20u) && (c & 0xFFFFu) == 0x10u && blk == 0x00010200u, "CMD17 without a data phase of 512 bytes");
        receiving = 1;
        block_at = done_at + bits(512 * 8 + 17);
    }
}

static void work(void)
{
    int bad = card_block_bad();

    if (rst && !host.reset_stuck && now >= reset_end)
        rst = 0;
    if ((clock_reg & 1u) && !host.clock_stuck && now >= stable_at)
        clock_reg |= 2u;
    if (running && now >= done_at) {
        running = 0;
        latch(late, late_err);
        if (late_err) {
            cmd_stuck = 1;
            busy = 0;
        }
    }
    if (receiving && now >= block_at && !left) {
        if (bad == BAD_CRC) {
            receiving = 0;
            dat_stuck = 1;
            latch(0, E_DATA_CRC);
            card_block_sent();
        } else if (!bad) {
            left = 128;
            latch(S_RRDY, 0);
        }
    }
    if (busy && !running && !card_dat0_low()) {
        busy = 0;
        latch(S_XFER, 0);
    }
    if (((busy && !running) || (receiving && !left)) && now >= done_at + US(8192u << timeout)) {
        receiving = busy = 0;
        dat_stuck = 1;
        latch(0, E_DATA_TIMEOUT);
    }
}

uint32_t emmc_rd(uint32_t off, uint32_t size)
{
    uint32_t w;

    work();
    CHECK(size == (off == CLOCK ? 2 : off == SWRST ? 1 : 4), "register %02x read with size %u", off, size);
    switch (off) {
    case RESP:
        return resp0;
    case BUF:
        if (!left) {
            t_fail("buffer read while it is empty");
            return 0;
        }
        memcpy(&w, card_block() + 4 * (128 - left), 4);
        if (!--left) {
            receiving = 0;
            latch(S_XFER, 0);
            card_block_sent();
        }
        return w;
    case PRESENT:
        return (running || cmd_stuck ? 1u : 0u) | (receiving || busy || dat_stuck ? 2u : 0u) | (left ? 1u << 11 : 0u) |
               (present() ? 7u << 16 : 0u) | (card_dat0_low() ? 0u : 1u << 20);
    case CLOCK:
        return clock_reg;
    case SWRST:
        return rst;
    case INT_STS:
        return st;
    default:
        t_fail("register %02x read", off);
        return 0;
    }
}

static void software_reset(uint32_t v)
{
    rst = v;
    reset_end = now + RESET_TIME;
    if (v & 1u) {
        works = !host.reset_twice || was_reset;
        was_reset = 1;
        clear_all();
        card_clock(0);
        return;
    }
    if (v & 2u) {
        running = cmd_stuck = 0;
        st &= ~(uint32_t)S_CMD;
    }
    if (v & 4u) {
        receiving = busy = dat_stuck = 0;
        left = 0;
        st &= ~(uint32_t)(S_XFER | S_RRDY);
    }
}

void emmc_wr(uint32_t off, uint32_t size, uint32_t v)
{
    work();
    CHECK(size == (off == CLOCK ? 2 : off >= HOST_CTRL && off <= SWRST ? 1 : 4), "register %02x written with size %u", off, size);
    CHECK(!rst || host.reset_stuck, "register %02x written during a software reset", off);
    if (off == SWRST) {
        software_reset(v);
        return;
    }
    was_reset = 0;
    if (off == BLK || off == ARG || off == XFER_CMD)
        CHECK(!running, "register %02x is locked: a command is on its way", off);
    switch (off) {
    case BLK:
        blk = v;
        break;
    case ARG:
        arg = v;
        break;
    case XFER_CMD:
        command(v);
        break;
    case HOST_CTRL:
        CHECK(!(v & 0x22u), "more than one data line");
        host_ctrl = v;
        break;
    case POWER:
        CHECK(v == KW_DT_EMMC0_PWR, "power byte %02x, not that of the devicetree", v);
        power = present() && (v >> 1 & 7u) == 7u ? v : 0;       /* 7 = 3.3 V / 7은 3.3 V다 */
        card_supply(power & 1u);
        set_clock();
        break;
    case CLOCK:
        CHECK(!(v & 4u) || (clock_reg & 2u), "card clock switched on before the internal clock is stable");
        CHECK(!(clock_reg & 4u) || !((v ^ clock_reg) & 0xFFC0u), "the divider changes while the card clock runs");
        if ((v & 1u) && !(clock_reg & 1u))
            stable_at = now + CLOCK_TIME;
        clock_reg = (v & ~2u) | (v & 1u ? clock_reg & 2u : 0u);
        if (!present())
            clock_reg &= ~4u;
        set_clock();
        break;
    case TIMEOUT:
        CHECK(v <= 0x0Eu, "data time-out value %02x is reserved", v);
        timeout = v & 15u;
        break;
    case INT_STS:
        st &= ~(v & ~(uint32_t)S_ERR);
        if (!(st >> 16))
            st &= ~(uint32_t)S_ERR;
        break;
    case INT_STS_EN:
        en = v;
        break;
    case INT_SIG_EN:
        CHECK(!v, "interrupt signals enabled: the ROM takes no interrupt");
        break;
    default:
        t_fail("register %02x written", off);
    }
}

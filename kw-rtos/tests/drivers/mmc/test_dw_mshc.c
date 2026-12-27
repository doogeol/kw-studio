/* The driver of the DW MSHC against its register model and the model of an eMMC device, on the stand-in of the kernel.
 *
 * Most cases run below probe(): the test switches the clocks on, calls dw_mshc_hw_init() and walks the device through CMD0 to
 * CMD7 itself (mmc_walk.c). The interrupt line of a device that was not probed is off, so every request polls. The same
 * cases run a second time with interrupts, and others that need a probed device run at all, where MMC_TEST_ATTACHED is 1: the
 * eMMC subsystem attaches the device then.
 * 커널 대역에서 DW MSHC 드라이버를 레지스터 모델 및 eMMC 장치 모델과 함께 시험한다. 대부분의 케이스는 probe() 아래에서
 * 실행한다. 테스트가 직접 클록을 켜고 dw_mshc_hw_init()을 호출하며 CMD0부터 CMD7까지 장치를 진행시킨다(mmc_walk.c). probe하지
 * 않은 장치는 인터럽트 선이 꺼져 있어 모든 요청을 폴링한다. MMC_TEST_ATTACHED가 1이면 eMMC 서브시스템이 장치를 연결한다. 이때
 * 같은 케이스를 인터럽트로 다시 실행하며 probe를 마친 장치가 필요한 다른 케이스도 실행한다. */
#include <stdio.h>
#include <string.h>
#include "devicetree_generated.h"
#include "dw_fixture.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/dw_mshc.h>
#include <kw/reg.h>
#include "mmc/dw_mshc.h"
#include <kw/emmc.h>
#include <kw/guard.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "kw_test.h"
#include "mmcclk.h"
#include "mmc_walk.h"

#ifndef MMC_TEST_ATTACHED
#define MMC_TEST_ATTACHED 0
#endif

int kw_test_checks, kw_test_failures;

void kw_test_fail(const char *file, int line, const char *condition)
{
    kw_test_failures++;
    printf("  FAIL %s:%d: %s\n", file, line, condition);
}

#define DEV     (&kw_dev_emmc)
#define BASE    KW_DT_EMMC_REG_BASE
#define CFG     ((const struct dw_mshc_cfg *)DEV->cfg)
#define DATA    ((struct dw_mshc_data *)DEV->data)
#define PART    (CFG->bus_width == 8u ? 'A' : 'B')      /* the derived board has the older device, too
                                                         * 파생 보드에는 구형 장치도 있다. */
#define WIDTH   ((uint32_t)CFG->bus_width)
#define NBLK    256u

static uint8_t raw_out[NBLK * 512u + 32u] __attribute__((aligned(64))), raw_in[NBLK * 512u + 32u] __attribute__((aligned(64)));

/* ---- what the driver does with the registers --------------------------------------------------------------------------
 * 드라이버의 레지스터 처리 */
static struct {
    uint32_t runs, idle_runs;           /* runs of the handler with and without a cause
                                         * 원인이 있을 때와 없을 때의 핸들러 실행 횟수 */
    uint32_t words, most_words;         /* FIFO accesses of this run, of the longest run
                                         * 이번 실행과 가장 긴 실행에서의 FIFO 접근 횟수 */
    uint32_t clock_off;                 /* accesses while a clock of the node was off / 노드의 클록 하나가 꺼진 동안의 접근 */
    uint32_t dma_resets, reset_live;    /* resets of the DMA; live mappings at the last one
                                         * DMA 리셋 횟수와 마지막 리셋에서 유효했던 매핑 수 */
    uint32_t bmod;                      /* the last value of BMOD that switches the internal DMA on
                                         * 내부 DMA를 켜는 BMOD의 마지막 값 */
    uint32_t cmd0;                      /* first command word with the start bit that is no clock command
                                         * 시작 비트가 켜진 명령 워드 중 클록 명령이 아닌 첫 워드 */
    uint32_t rint_cleared, mask_cleared;    /* order of the first writes to both, 0: none
                                             * 두 곳에 처음 쓴 순서다. 0이면 쓰지 않았다. */
    uint32_t order;
} seen;

static void watch(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    const uint32_t off = (uint32_t)(addr - BASE);

    (void)arg; (void)width;
    if (off >= 0x1000u)
        return;
    seen.clock_off += mmcclk_on[0] <= 0 || mmcclk_on[1] <= 0;
    if (off == 0x40u) {
        seen.runs += value != 0u;
        seen.idle_runs += value == 0u;
        seen.words = 0;
    } else if (off == 0x100u || off == 0x200u) {
        if (++seen.words > seen.most_words)
            seen.most_words = seen.words;
    } else if (is_write && off == 0x00u && (value & 4u) != 0u) {
        seen.dma_resets++;
        seen.reset_live = kw_sim_dma_live();
    } else if (is_write && off == 0x80u && (value & 0x80u) != 0u) {
        seen.bmod = value;
    } else if (is_write && off == 0x2Cu && (value & 0x80200000u) == 0x80000000u && seen.cmd0 == 0u) {
        seen.cmd0 = value;
    } else if (is_write && off == 0x44u && seen.rint_cleared == 0u) {
        seen.rint_cleared = ++seen.order;
    } else if (is_write && off == 0x24u && seen.mask_cleared == 0u) {
        seen.mask_cleared = ++seen.order;
    }
}

/* ---- set-up -------------------------------------------------------------------------------------------------------------
 * 설정 */
static struct dw_mshc_cfg cfg2;             /* of dev2: the configuration of the node, changed by a test
                                             * dev2의 노드 설정을 테스트가 바꾼다. */
static struct kw_device dev2;               /* the same data, for cases below probe()
                                             * probe() 아래에서 실행할 케이스에 같은 데이터를 쓴다. */
static int sector;

/* depth: words of the FIFO of the model and of the configuration of dev2.
 * depth는 모델과 dev2 설정의 FIFO 워드 수다. */
static void power_on_with(uint32_t depth)
{
    kw_sim_bus_reset();
    kw_stub_reset();
    memset(DEV->state, 0, sizeof *DEV->state);
    memset(DATA, 0, sizeof *DATA);
    memset(&seen, 0, sizeof seen);
    dw_fixture_map(PART, depth);
    kw_sim_watch(watch, NULL);
    cfg2 = *CFG;
    cfg2.fifo_depth = (uint16_t)depth;
    dev2 = (struct kw_device){ DEV->api, &cfg2, DEV->data, DEV->state, DEV->drv };
}
static void power_on(void) { power_on_with(CFG->fifo_depth); }

/* The controller ready for commands, below probe(). dev: with DEV->data.
 * probe() 아래에서 컨트롤러가 명령을 받을 준비가 되었다. dev는 DEV->data를 쓴다. */
static int bring_up(const struct kw_device *dev)
{
    const struct dw_mshc_cfg *cfg = dev->cfg;

    CHECK(kw_dev_init(0) == 0);             /* the clock controller is a device, too / 클록 컨트롤러도 장치다. */
    kw_stub_start();
    CHECK(kw_clk_enable(&cfg->res.clk) == KW_OK && kw_clk_enable(&cfg->clk_ciu) == KW_OK);
    kw_mmc_host_init(dev);
    DATA->host.max_blocks = NBLK;
    return dw_mshc_hw_init(dev);
}

/* Down to the transfer state at the full speed of the board.
 * 보드의 최고 속도로 전송 상태까지 진행한다. */
static void start_below(const struct kw_device *dev)
{
    CHECK(bring_up(dev) == KW_OK);
    CHECK(walk_up(dev, CFG->max_hz, WIDTH, &sector) == KW_OK);
}

static uint8_t pattern(uint32_t block, uint32_t i) { return (uint8_t)(block * 29u + i * 7u + (i >> 8) + 3u); }

static void fill(uint8_t *p, uint32_t block, uint32_t n)
{
    uint32_t i;

    for (i = 0; i < n * 512u; i++)
        p[i] = pattern(block + i / 512u, i % 512u);
}

static int same(const uint8_t *p, uint32_t block, uint32_t n)
{
    uint32_t i;

    for (i = 0; i < n * 512u; i++)
        if (p[i] != pattern(block + i / 512u, i % 512u))
            return 0;
    return 1;
}

static int on_medium(uint32_t block, uint32_t n)
{
    uint8_t b[512];
    uint32_t i;

    for (i = 0; i < n; i++) {
        emmc_card_peek(&dw_card, 0, block + i, b);
        if (!same(b, block + i, 1))
            return 0;
    }
    return 1;
}

/* The controller behind a request, seen from inside (val[9] is INTMASK): at rest, nothing pending, nothing left in the FIFO.
 * 요청 뒤 컨트롤러 내부 상태를 확인한다(val[9]는 INTMASK). 유휴 상태이며 대기 중인 원인이 없고 FIFO가 비어 있다. */
static int is_clean(void)
{
    return dw_hw.data == 0u && dw_hw.count == 0u && !dw_hw.pending && !dw_hw.stuck && !dw_hw.sticky && dw_hw.running == 0u &&
           dw_hw.rint == 0u && dw_hw.val[9] == 0u && !kw_sim_irq_level(KW_DT_EMMC_IRQ) &&
           DATA->req == NULL && DATA->host.irq_lock.locked == 0u;
}

static void no_violations(void)
{
    CHECK(kw_sim_violations == 0u && emmc_card_violations(&dw_card) == 0u && seen.clock_off == 0u);
}

/* ---- commands ---------------------------------------------------------------------------------------------------------------
 * 명령 */
static void test_command_words(void)
{
    static const struct { uint8_t opcode, flags; uint32_t word; } table[] = {
        { 0,  KW_MMC_RSP_NONE | KW_MMC_F_INIT, 0xA000A000u }, { 0, KW_MMC_RSP_NONE, 0xA0002000u },
        { 1,  KW_MMC_RSP_R3,  0xA0002041u }, { 2,  KW_MMC_RSP_R2,  0xA00021C2u }, { 3,  KW_MMC_RSP_R1,  0xA0002143u },
        { 5,  KW_MMC_RSP_R1B, 0xA0002145u }, { 6,  KW_MMC_RSP_R1B, 0xA0002146u }, { 7,  KW_MMC_RSP_R1,  0xA0002147u },
        { 7,  KW_MMC_RSP_NONE, 0xA0002007u }, { 9,  KW_MMC_RSP_R2, 0xA00021C9u }, { 12, KW_MMC_RSP_R1B, 0xA000414Cu },
        { 13, KW_MMC_RSP_R1,  0xA000014Du }, { 16, KW_MMC_RSP_R1,  0xA0002150u }, { 23, KW_MMC_RSP_R1,  0xA0002157u },
        { 35, KW_MMC_RSP_R1,  0xA0002163u }, { 36, KW_MMC_RSP_R1,  0xA0002164u }, { 38, KW_MMC_RSP_R1B, 0xA0002166u },
        { 8,  KW_MMC_RSP_R1 | KW_MMC_DATA_READ,  0xA0002348u }, { 17, KW_MMC_RSP_R1 | KW_MMC_DATA_READ,  0xA0002351u },
        { 18, KW_MMC_RSP_R1 | KW_MMC_DATA_READ,  0xA0002352u }, { 24, KW_MMC_RSP_R1 | KW_MMC_DATA_WRITE, 0xA0002758u },
        { 25, KW_MMC_RSP_R1 | KW_MMC_DATA_WRITE, 0xA0002759u },
    };
    struct kw_mmc_req q;
    uint32_t i;

    power_on();
    CHECK(bring_up(DEV) == KW_OK && walk_ios(DEV, 400000, 1, KW_MMC_TIMING_LEGACY) == KW_OK);
    dw_card.fault.absent = 1;                   /* the word is what counts: nothing answers, nothing is broken
                                                 * 명령 워드가 중요하다. 응답이 없어도 고장 난 것은 없다. */
    for (i = 0; i < sizeof table / sizeof table[0]; i++) {
        q = (struct kw_mmc_req){ .arg = 0x1234u + i, .buf = raw_in, .blocks = 1, .timeout_ms = 1, .opcode = table[i].opcode,
                                 .flags = table[i].flags };
        dw_hw.ncmds = 0;
        CHECK(door_request(DEV, &q) == ((table[i].flags & KW_MMC_RSP_PRESENT) != 0u ? KW_ETIMEOUT : KW_OK));
        CHECK(dw_hw.ncmds == 1u && dw_hw.cmds[0] == table[i].word);
        CHECK(kw_reg_read32(BASE + 0x28u) == 0x1234u + i);
    }
    CHECK(is_clean());
    no_violations();
}

static void test_bad_requests(void)
{
    struct kw_mmc_req q = { .buf = raw_in, .blocks = 1, .timeout_ms = 10, .opcode = 17, .flags = KW_MMC_RSP_R1 | KW_MMC_DATA_READ };
    uint32_t issued;

    power_on();
    start_below(DEV);
    issued = dw_hw.issued;
    q.blocks = 0;
    CHECK(door_request(DEV, &q) == KW_EINVAL);
    q.blocks = NBLK + 1u;
    CHECK(door_request(DEV, &q) == KW_EINVAL);
    q.blocks = 1;
    q.flags |= KW_MMC_DATA_WRITE;
    CHECK(door_request(DEV, &q) == KW_EINVAL);
    CHECK(dw_hw.issued == issued && is_clean());
    no_violations();
}

static void test_long_response(void)
{
    const uint32_t *cid = emmc_card_cid(&dw_card);
    int s;

    power_on();
    CHECK(bring_up(DEV) == KW_OK && walk_ios(DEV, 400000, 1, KW_MMC_TIMING_LEGACY) == KW_OK);
    kw_drv_udelay(1000u);
    CHECK(walk_cmd(DEV, 0, 0, KW_MMC_F_INIT) == KW_OK && walk_cmd(DEV, 1, 0x40FF8080u, KW_MMC_RSP_R3) == KW_OK);
    CHECK(walk_cmd(DEV, 2, 0, KW_MMC_RSP_R2) == KW_OK);
    CHECK(walk_req.resp[3] == cid[3] && walk_req.resp[2] == cid[2] && walk_req.resp[1] == cid[1] &&
          (walk_req.resp[0] & 0xFFFFFF00u) == (cid[0] & 0xFFFFFF00u) && cid[3] != cid[2] && cid[2] != cid[1]);
    CHECK(walk_up(DEV, CFG->max_hz, WIDTH, &s) == KW_OK && s == (PART == 'A'));
    CHECK(walk_cmd(DEV, 13, WALK_RCA, KW_MMC_RSP_R1) == KW_OK && walk_req.resp[0] == 0x00000900u && walk_req.err == 0u);
    CHECK(is_clean());
    no_violations();
}

/* ---- the clock and the width ----------------------------------------------------------------------------------------------
 * 클록과 폭 */
static void test_ios(void)
{
    static const struct { uint32_t ask, hz, div; } rate[] = {
        { 400000, 400000, 130 }, { 26000000, 26000000, 2 }, { 25999999, 17333333, 3 }, { 52000000, 52000000, 1 },
        { 51999999, 26000000, 2 }, { 203922, 203921, 255 }, { 103999999, 52000000, 1 }, { 104000000, 104000000, 0 },
        { 200000000, 104000000, 0 },
    };
    const struct kw_mmc_ios off = { .clock_hz = 400000, .bus_width = 1, .power = KW_MMC_POWER_OFF };
    uint32_t i, n;

    power_on();
    CHECK(bring_up(DEV) == KW_OK);
    CHECK(dw_mshc_model_hz(&dw_hw) == 0u && DATA->host.actual_hz == 0u && dw_hw.clk_cmds == 1u);
    for (i = 0; i < sizeof rate / sizeof rate[0]; i++) {
        n = dw_hw.clk_cmds;
        CHECK(walk_ios(DEV, rate[i].ask, 1, KW_MMC_TIMING_LEGACY) == KW_OK);
        CHECK(DATA->host.actual_hz == rate[i].hz && dw_mshc_model_hz(&dw_hw) == rate[i].hz && dw_hw.sh_div == rate[i].div);
        CHECK(dw_card.hz == rate[i].hz);
        CHECK(dw_hw.clk_cmds == n + (i == sizeof rate / sizeof rate[0] - 1u ? 0u : 3u));    /* the last one changes nothing
             * 마지막 것은 아무것도 바꾸지 않는다. */
    }
    n = dw_hw.clk_cmds;
    CHECK(walk_ios(DEV, 203920, 1, KW_MMC_TIMING_LEGACY) == KW_EINVAL);
    CHECK(walk_ios(DEV, 400000, 2u * WIDTH, KW_MMC_TIMING_LEGACY) == KW_EINVAL);
    CHECK(dw_hw.clk_cmds == n && DATA->host.actual_hz == 104000000u);
    for (i = 1; i <= WIDTH; i *= i == 1u ? 4u : 2u) {
        CHECK(walk_ios(DEV, 400000, i, KW_MMC_TIMING_LEGACY) == KW_OK);
        CHECK(dw_card.width == i && dw_card.hz == 400000u);
    }
    CHECK(door_set_ios(DEV, &off) == KW_OK && DATA->host.actual_hz == 0u && dw_card.hz == 0u);
    CHECK(walk_ios(DEV, 400000, 1, KW_MMC_TIMING_LEGACY) == KW_OK && dw_card.hz == 400000u);     /* the same rate again
         * 다시 같은 속도 */
    CHECK(walk_ios(DEV, 0, 1, KW_MMC_TIMING_LEGACY) == KW_OK && dw_card.hz == 0u && DATA->host.actual_hz == 0u);
    CHECK(is_clean());
    no_violations();
}

static void test_hw_reset(void)
{
    uint32_t pulses, i;
    int r;

    power_on();
    start_below(DEV);
    r = door_hw_reset(DEV);
    for (pulses = 0, i = 0; i < dw_card.nlog; i++)
        pulses += dw_card.log[i].what == EMMC_EV_RST_N;
    if ((CFG->flags & DW_MSHC_F_HW_RESET) != 0u)
        CHECK(r == KW_OK && pulses == 1u);
    else
        CHECK(r == KW_ENOTSUP && pulses == 0u);
    CHECK(dw_card.hz == CFG->max_hz && dw_mshc_model_hz(&dw_hw) == CFG->max_hz);             /* the clock goes on
         * 클록이 켜진다. */
    CHECK(walk_cmd(DEV, 13, WALK_RCA, KW_MMC_RSP_R1) == KW_OK);
    no_violations();
}

/* A device that hangs in its busy state is reached all the same: the clock change does not wait for it.
 * 장치가 사용 중에 멈춰도 클록 변경은 장치를 기다리지 않으므로 여전히 접근할 수 있다. */
static void test_stuck_device(void)
{
    power_on();
    start_below(DEV);
    fill(raw_out, 1, 1);
    dw_card.fault.stuck_prg = 1;
    CHECK(walk_data(DEV, 24, sector ? 40 : 40 * 512, KW_MMC_DATA_WRITE, raw_out, 1, 100) == KW_OK);
    kw_drv_udelay(1000000u);
    CHECK(door_busy(DEV) == 1);
    CHECK(walk_up(DEV, CFG->max_hz, WIDTH, &sector) == KW_OK && door_busy(DEV) == 0);
    CHECK(walk_rw(DEV, sector, 5, raw_out, 1, KW_MMC_DATA_WRITE) == KW_OK);
    no_violations();
}

/* ---- commands that the controller does not take ------------------------------------------------------------------------------
 * 컨트롤러가 받아들이지 않는 명령 */
static void hle(uint32_t options)
{
    uint32_t n, drops, before, k;

    dw_hw.options |= options;
    for (drops = 1; drops <= 2u; drops++) {
        before = dw_card.commands[13];
        dw_hw.fault.drops = drops;
        CHECK(walk_cmd(DEV, 13, WALK_RCA, KW_MMC_RSP_R1) == KW_OK && walk_req.err == 0u);
        CHECK(dw_card.commands[13] == before + 1u && dw_hw.fault.drops == 0u && is_clean());
        /* Each of the three clock commands of a new rate.
         * 새 속도를 설정하는 클록 명령 세 개 각각 */
        for (k = 0; k < 3u; k++) {
            CHECK(walk_ios(DEV, 400000, WIDTH, KW_MMC_TIMING_LEGACY) == KW_OK);
            n = dw_hw.clk_cmds;
            dw_hw.fault.clk_drop_after = k;
            dw_hw.fault.clk_drops = drops;
            CHECK(walk_ios(DEV, CFG->max_hz, WIDTH, KW_MMC_TIMING_HS) == KW_OK);
            CHECK(dw_hw.clk_cmds == n + 3u && dw_card.hz == CFG->max_hz && dw_hw.fault.clk_drops == 0u);
        }
    }
    before = dw_card.commands[13];
    dw_hw.fault.drops = 3;
    CHECK(walk_cmd(DEV, 13, WALK_RCA, KW_MMC_RSP_R1) == KW_ETIMEOUT && walk_req.err == KW_MMC_ERR_HOST);
    CHECK(walk_req.resp[0] == 0u && dw_card.commands[13] == before && is_clean());
    CHECK(walk_cmd(DEV, 13, WALK_RCA, KW_MMC_RSP_R1) == KW_OK && dw_card.commands[13] == before + 1u);
    /* A clock command that is dropped three times: the caller hears of it, and the next call starts anew.
     * 클록 명령을 세 번 버리면 호출자에게 알리고 다음 호출은 처음부터 다시 시작한다. */
    dw_hw.fault.clk_drops = 3;
    CHECK(walk_ios(DEV, 400000, WIDTH, KW_MMC_TIMING_LEGACY) == KW_ETIMEOUT && DATA->host.actual_hz == 0u);
    CHECK(walk_ios(DEV, CFG->max_hz, WIDTH, KW_MMC_TIMING_HS) == KW_OK && dw_card.hz == CFG->max_hz);
    CHECK(walk_rw(DEV, sector, 77, raw_out + 1, 2, KW_MMC_DATA_WRITE) == KW_OK && on_medium(77, 2));
    dw_hw.options &= ~options;
}

static void test_dropped_commands(void)
{
    fill(raw_out + 1, 77, 2);
    hle(0);
    hle(DW_MODEL_HLE_STICKY);
}

/* The start bit never clears.
 * 시작 비트가 지워지지 않는다. */
static void test_stuck_start(void)
{
    uint64_t t;
    uint32_t resets, clocks, before;

    resets = dw_hw.resets;
    clocks = dw_hw.clk_cmds;
    before = dw_card.commands[13];
    dw_hw.fault.stuck = 3;
    t = kw_sim_time_us();
    CHECK(walk_cmd(DEV, 13, WALK_RCA, KW_MMC_RSP_R1) == KW_ETIMEOUT && walk_req.err == KW_MMC_ERR_HOST);
    t = kw_sim_time_us() - t;
    CHECK(t >= 30000u && t < 31000u);
    CHECK(dw_hw.resets == resets + 1u && dw_hw.clk_cmds == clocks + 1u && dw_mshc_model_hz(&dw_hw) == CFG->max_hz);
    CHECK(dw_card.commands[13] == before && is_clean());
    CHECK(walk_cmd(DEV, 13, WALK_RCA, KW_MMC_RSP_R1) == KW_OK && dw_card.commands[13] == before + 1u);

    /* Left over from a clock change: it must not lock the argument of the next command.
     * 클록 변경 뒤 남은 비트가 다음 명령의 인수 쓰기를 막으면 안 된다. */
    dw_hw.fault.stuck = 3;
    CHECK(walk_ios(DEV, 400000, WIDTH, KW_MMC_TIMING_LEGACY) == KW_ETIMEOUT);
    CHECK(kw_reg_read32(BASE + 0x2Cu) >> 31 == 1u);
    CHECK(walk_ios(DEV, CFG->max_hz, WIDTH, KW_MMC_TIMING_HS) == KW_OK && dw_card.hz == CFG->max_hz);
    dw_hw.fault.stuck = 3;
    CHECK(walk_ios(DEV, 400000, WIDTH, KW_MMC_TIMING_LEGACY) == KW_ETIMEOUT);
    before = kw_sim_violations;
    CHECK(walk_cmd(DEV, 16, 512, KW_MMC_RSP_R1) == KW_ETIMEOUT);        /* the card clock is off: what counts is the register
         * 카드 클록이 꺼져 있으므로 레지스터 값이 중요하다. */
    CHECK(kw_reg_read32(BASE + 0x28u) == 512u && kw_sim_violations == before + 1u);
    kw_sim_violations = before;
    CHECK(walk_ios(DEV, CFG->max_hz, WIDTH, KW_MMC_TIMING_HS) == KW_OK);
    CHECK(walk_cmd(DEV, 13, WALK_RCA, KW_MMC_RSP_R1) == KW_OK && is_clean());
}

/* No answer. The error is visible 2 us before Command Done, which must not end the next request.
 * 응답이 없다. 오류가 Command Done보다 2 us 먼저 보인다. 이 Command Done이 다음 요청을 끝내면 안 된다. */
static void test_silent_device(void)
{
    uint32_t i;

    for (i = 0; i < 2u; i++) {
        dw_card.fault.silent_cmd = 0;
        CHECK(walk_cmd(DEV, 13, WALK_RCA, KW_MMC_RSP_R1) == KW_ETIMEOUT);
        CHECK(walk_req.err == KW_MMC_ERR_RSP_TIMEOUT && walk_req.resp[0] == 0u);
        CHECK(walk_cmd(DEV, 16, 512, KW_MMC_RSP_R1) == KW_OK);
        CHECK((walk_req.resp[0] & 0x00800900u) == 0x00800900u);     /* the answer to CMD16 with COM_CRC_ERROR, not an old one
             * 이전 응답이 아닌 COM_CRC_ERROR가 있는 CMD16 응답 */
        CHECK(walk_cmd(DEV, 13, WALK_RCA, KW_MMC_RSP_R1) == KW_OK && walk_req.resp[0] == 0x00000900u && is_clean());
        dw_card.fault.silent_cmd = 0;
        CHECK(walk_data(DEV, 17, 0, KW_MMC_DATA_READ, raw_in, 1, 100) == KW_ETIMEOUT);  /* no data phase, no DTO
             * 데이터 단계도 DTO도 없다. */
        CHECK(walk_req.err == KW_MMC_ERR_RSP_TIMEOUT && is_clean() && walk_settle(DEV) == KW_OK);
        dw_hw.options ^= DW_MODEL_RESP_LATE_OFF;
    }
}

/* ---- data -----------------------------------------------------------------------------------------------------------------------
 * 데이터 */
/* Writes and reads n blocks at an odd address.
 * 홀수 주소에서 n블록을 쓰고 읽는다. */
static void round_trip(const struct kw_device *dev, uint32_t block, uint32_t n)
{
    const struct dw_mshc_cfg *cfg = dev->cfg;
    const uint32_t limit = n * 128u / (cfg->fifo_depth < 256u ? cfg->fifo_depth / 2u : 128u) + 4u;
    uint32_t most = cfg->fifo_depth < 128u ? cfg->fifo_depth : 128u, runs;

    fill(raw_out + 1, block, n);
    raw_out[0] = raw_out[n * 512u + 1u] = 0x5Au;
    memset(raw_in, 0xEE, sizeof raw_in);
    seen.most_words = 0;
    runs = seen.runs;
    CHECK(walk_rw(dev, sector, block, raw_out + 1, n, KW_MMC_DATA_WRITE) == KW_OK && is_clean());
    CHECK(on_medium(block, n));
    CHECK(seen.most_words <= most && seen.most_words != 0u && seen.runs - runs <= limit);
    runs = seen.runs;
    CHECK(walk_rw(dev, sector, block, raw_in + 1, n, KW_MMC_DATA_READ) == KW_OK && is_clean());
    CHECK(same(raw_in + 1, block, n) && raw_in[0] == 0xEEu && raw_in[n * 512u + 1u] == 0xEEu);
    CHECK(seen.most_words <= most && seen.runs - runs <= limit);
}

static void test_transfers(void)
{
    static const uint32_t counts[] = { 1, 2, 64, NBLK };
    const uint32_t max = DATA->host.max_blocks;
    uint32_t i, plain;

    for (plain = 0; plain < 2u; plain++) {
        dw_hw.options ^= DW_MODEL_TXDR_NEEDED;
        for (i = 0; i < 4u; i++)
            if (counts[i] <= max)
                round_trip(DEV, 1000u + 300u * i, counts[i]);
    }
    /* A device that is busy for 50 ms behind every block, also behind the last one: TXDR must not call the handler then.
     * 마지막 블록을 포함해 매 블록 뒤 50 ms 동안 사용 중인 장치다. 그동안 TXDR가 핸들러를 호출하면 안 된다. */
    dw_card.fault.busy_us = 50000;
    round_trip(DEV, 3000, 16);
    dw_card.fault.busy_us = 300;
    CHECK(door_busy(DEV) == 0);
}

/* The data arrives while something else keeps the processor: the FIFO fills up and the controller stops the clock. After the
 * time of TMOUT it says so, and the transfer goes on.
 * 프로세서가 다른 일을 하는 동안 데이터가 도착해 FIFO가 차고 컨트롤러가 클록을 멈춘다. TMOUT 시간이 지나면 이를 알리고 전송은
 * 계속된다. */
static void pause_long(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < 20u; i++)
        kw_sim_time_advance(100000);
}

static void test_stopped_clock(void)
{
    uint32_t dir, at, stops = dw_hw.clock_stops, htos = dw_hw.htos;

    fill(raw_out + 1, 500, 16);
    for (dir = 0; dir < 2u; dir++) {
        for (at = 1; at < 1200u; at += 97u) {
            kw_sim_at_access(at, pause_long, NULL);
            memset(raw_in, 0, sizeof raw_in);
            if (dir == 0u) {
                CHECK(walk_rw(DEV, sector, 500, raw_out + 1, 16, KW_MMC_DATA_WRITE) == KW_OK && on_medium(500, 16));
            } else {
                CHECK(walk_rw(DEV, sector, 500, raw_in + 1, 16, KW_MMC_DATA_READ) == KW_OK && same(raw_in + 1, 500, 16));
            }
            CHECK(is_clean());
        }
    }
    kw_sim_at_access(1, NULL, NULL);
    CHECK(dw_hw.clock_stops > stops && dw_hw.htos > htos);
}

/* ---- errors ---------------------------------------------------------------------------------------------------------------------------
 * 오류 */
static void test_errors(void)
{
    static const struct { uint32_t rint; uint8_t err; int r; } cause[] = {
        { 0x0002, KW_MMC_ERR_RSP_BAD, KW_EIO }, { 0x0040, KW_MMC_ERR_RSP_CRC, KW_EIO },
        { 0x0100, KW_MMC_ERR_RSP_TIMEOUT, KW_ETIMEOUT }, { 0x0080, KW_MMC_ERR_DATA_CRC, KW_EIO },
        { 0x0200, KW_MMC_ERR_DATA_TIMEOUT, KW_ETIMEOUT }, { 0x0800, KW_MMC_ERR_FIFO, KW_EIO },
        { 0x2000, KW_MMC_ERR_DATA_END, KW_EIO }, { 0x8000, KW_MMC_ERR_DATA_END, KW_EIO },
    };
    uint32_t i, k, n, dto;
    int r;

    fill(raw_out, 600, 8);
    CHECK(walk_rw(DEV, sector, 600, raw_out, 8, KW_MMC_DATA_WRITE) == KW_OK);
    for (dto = 0; dto < 2u; dto++) {                        /* with and without Data Transfer Over behind the error
                                                             * 오류 뒤 Data Transfer Over가 있는 경우와 없는 경우 */
        dw_hw.options ^= DW_MODEL_DTO_ON_ERROR;
        for (i = 0; i < 4u * sizeof cause / sizeof cause[0]; i++) {
            const uint32_t c = i / 4u, dir = (i & 1u) != 0u ? KW_MMC_DATA_WRITE : KW_MMC_DATA_READ;
            const int is_rsp = (cause[c].rint & 0x142u) != 0u;

            n = (i & 2u) != 0u ? 8u : 1u;
            if (n > 1u)
                CHECK(walk_cmd(DEV, 23, n, KW_MMC_RSP_R1) == KW_OK);
            dw_hw.fault.rint = cause[c].rint;
            dw_hw.fault.rint_block = n / 2u;
            r = walk_data(DEV, (dir == KW_MMC_DATA_READ ? 17u : 24u) + (n > 1u), sector ? 600 : 600 * 512, dir,
                          dir == KW_MMC_DATA_READ ? raw_in : raw_out, n, 1000);
            CHECK(r == cause[c].r && walk_req.err == cause[c].err);
            CHECK(is_rsp ? walk_req.resp[0] == 0u : (walk_req.resp[0] & 0x1F00u) == 0x900u);
            CHECK(dw_hw.fault.rint == 0u && is_clean());
            for (k = 0; k < 2u && walk_settle(DEV) != KW_OK; k++)
                ;
            CHECK(k < 2u && walk_rw(DEV, sector, 600, raw_in, 8, KW_MMC_DATA_READ) == KW_OK && same(raw_in, 600, 8));
        }
    }
    /* The same from the device itself: a block that is damaged on the way, in both directions.
     * 장치 자체에서 같은 경우를 시험한다. 양방향으로 전송 중 블록이 손상된다. */
    dw_card.fault.rd_crc_block = 2;
    CHECK(walk_rw(DEV, sector, 600, raw_in, 8, KW_MMC_DATA_READ) == KW_EIO && walk_req.err == KW_MMC_ERR_DATA_CRC);
    CHECK(is_clean() && walk_settle(DEV) == KW_OK);
    dw_card.fault.wr_crc_block = 2;
    CHECK(walk_rw(DEV, sector, 600, raw_out, 8, KW_MMC_DATA_WRITE) == KW_EIO);
    CHECK((walk_req.err & KW_MMC_ERR_DATA_CRC) != 0u && is_clean() && walk_settle(DEV) == KW_OK);
    dw_card.fault.rsp_crc_cmd = 0;
    CHECK(walk_cmd(DEV, 13, WALK_RCA, KW_MMC_RSP_R1) == KW_EIO && walk_req.err == KW_MMC_ERR_RSP_CRC && walk_req.resp[0] == 0u);
    CHECK(walk_rw(DEV, sector, 600, raw_out, 8, KW_MMC_DATA_WRITE) == KW_OK && on_medium(600, 8));
}

/* Data that never starts, and nothing says so: the software limit ends the request, not before its time.
 * 데이터가 시작되지 않고 이를 알리는 신호도 없다. 소프트웨어 한도에 도달해야 요청이 끝난다. */
static void test_no_data(void)
{
    uint64_t t;

    dw_hw.fault.no_start = 1;
    t = kw_sim_time_us();
    CHECK(walk_data(DEV, 17, 0, KW_MMC_DATA_READ, raw_in, 1, 250) == KW_ETIMEOUT && walk_req.err == KW_MMC_ERR_HOST);
    t = kw_sim_time_us() - t;
    CHECK(t >= 250000u && t < 270000u && is_clean());
    CHECK(walk_settle(DEV) == KW_OK);
    round_trip(DEV, 700, 2);
}

/* The common cases on the device as it is: the transfer state at full speed.
 * 보드 최고 속도의 전송 상태인 장치에서 공통 케이스를 실행한다. */
static void common_cases(void)
{
    test_dropped_commands();
    test_stuck_start();
    test_silent_device();
    test_transfers();
    test_stopped_clock();
    test_errors();
    test_no_data();
    no_violations();
}

static void test_polled(void)
{
    power_on();
    start_below(DEV);
    CHECK((DEV->state->flags & KW_DEV_F_IRQ) == 0u);
    common_cases();
    CHECK(kw_stub_isr_count() == 0u);
}

/* ---- other integrations of the controller: below probe(), with a configuration of the test -----------------------------------
 * 컨트롤러의 다른 통합 방식은 테스트 자체 설정으로 probe() 아래에서 시험한다. */
static void test_fifo_depths(void)
{
    static const uint16_t depth[] = { 4, 8, 16, 32, 100, 256, 1024, 4096 };
    uint32_t i, plain;

    for (i = 0; i < 2u * sizeof depth / sizeof depth[0]; i++) {
        plain = i & 1u;
        power_on_with(depth[i / 2u]);
        dw_hw.options = plain != 0u ? DW_MODEL_TXDR_NEEDED : 0u;
        start_below(&dev2);
        CHECK(kw_reg_read32(BASE + 0x4Cu) == ((depth[i / 2u] % 16u == 0u ? 0x20000000u : 0u) |
                                               (depth[i / 2u] / 2u - 1u) << 16 | depth[i / 2u] / 2u));
        round_trip(&dev2, 100, 1);
        round_trip(&dev2, 200, 2);
        round_trip(&dev2, 300, 64);
        if (depth[i / 2u] >= 16u)
            round_trip(&dev2, 400, NBLK);
        dw_card.fault.busy_us = 50000;
        round_trip(&dev2, 700, 16);
        no_violations();
    }
}

static void test_versions(void)
{
    static const struct { uint32_t verid; uint16_t window; int r; } v[] = {
        { 0x5342270A, 0, KW_OK }, { 0x5342210A, 0, KW_OK }, { 0x5342240A, 0, KW_OK }, { 0x5432270A, 0, KW_OK },
        { 0x5342210A, 0x100, KW_OK }, { 0x5342270A, 0x200, KW_OK }, { 0, 0, KW_ENODEV }, { 0xFFFFFFFF, 0, KW_ENODEV },
    };
    uint32_t i, writes;

    for (i = 0; i < sizeof v / sizeof v[0]; i++) {
        power_on();
        dw_hw.verid = v[i].verid;
        cfg2.data_addr = v[i].window;
        writes = dw_hw.regs.nwrite;
        CHECK(bring_up(&dev2) == v[i].r);
        if (v[i].r != KW_OK) {
            CHECK(dw_hw.regs.nwrite == writes);
            continue;
        }
        CHECK(walk_up(&dev2, CFG->max_hz, WIDTH, &sector) == KW_OK);
        round_trip(&dev2, 50, 3);
        no_violations();
    }
    /* The property wins over VERID: with the wrong window every access is one that the model does not know.
     * 속성이 VERID보다 우선한다. 잘못된 창을 쓰면 모든 접근이 모델에서 모르는 접근이 된다. */
    power_on();
    cfg2.data_addr = 0x100;
    CHECK(bring_up(&dev2) == KW_OK && DATA->data_off == 0x100u);
    for (i = 0; i < 4u; i++) {
        power_on();
        dw_hw.data_width = i;
        CHECK(bring_up(DEV) == (i == 1u ? KW_OK : KW_ENOTSUP));
    }
    power_on();
    mmcclk_hz[1] = 0;
    CHECK(bring_up(DEV) == KW_EINVAL);
    power_on();
    dw_hw.fault.stuck_resets = 1;
    CHECK(bring_up(DEV) == KW_ETIMEOUT);
    CHECK(kw_sim_violations == 0u);
}

/* ---- a probed device -----------------------------------------------------------------------------------------------------------------
 * probe를 거친 장치 */
#if MMC_TEST_ATTACHED
static void start_attached(void)
{
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(DEV) && (DEV->state->flags & KW_DEV_F_IRQ) != 0u);
    CHECK(DATA->host.card.state == KW_EMMC_ST_READY);
    sector = PART == 'A';
}

static void test_probe(void)
{
    const uint8_t caps = (uint8_t)(KW_MMC_CAP_4BIT | (WIDTH == 8u ? KW_MMC_CAP_8BIT : 0u) |
                                   ((CFG->flags & DW_MSHC_F_HS) != 0u ? KW_MMC_CAP_HS : 0u) |
                                   ((CFG->flags & DW_MSHC_F_HW_RESET) != 0u ? KW_MMC_CAP_HW_RESET : 0u) |
                                   ((CFG->flags & DW_MSHC_F_INTERNAL_DMA) != 0u ? KW_MMC_CAP_DMA : 0u));

    power_on();
    start_attached();
    CHECK(seen.cmd0 == 0xA000A000u && seen.rint_cleared != 0u && seen.rint_cleared != seen.mask_cleared);
    CHECK(DATA->host.f_max == CFG->max_hz && DATA->host.caps == caps);
    CHECK(DATA->host.max_blocks == ((caps & KW_MMC_CAP_DMA) != 0u ? 64u : 256u));
    CHECK(DATA->host.actual_hz == CFG->max_hz && dw_card.width == WIDTH && dw_card.hz == CFG->max_hz);
    CHECK(mmcclk_on[0] == 1 && mmcclk_on[1] == 1 && dw_hw.resets == 1u && is_clean());
    no_violations();
}

static int probe_result(void)
{
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    (void)kw_dev_init(1);
    CHECK(!kw_dev_is_ready(DEV) && mmcclk_on[0] == 0 && mmcclk_on[1] == 0 && kw_sim_dma_live() == 0u);
    CHECK(seen.clock_off == 0u && kw_sim_violations == 0u);
    return kw_dev_error(DEV);
}

static void test_probe_fails(void)
{
    power_on();
    dw_card.fault.absent = 1;
    CHECK(probe_result() == KW_ENODEV && dw_mshc_model_hz(&dw_hw) == 0u);
    power_on();
    dw_hw.verid = 0;
    CHECK(probe_result() == KW_ENODEV && dw_hw.issued == 0u);
    power_on();
    dw_hw.data_width = 2;
    CHECK(probe_result() == KW_ENOTSUP);
    power_on();
    dw_hw.fault.drops = 0xFFFFFFFFu;            /* the controller takes no command: a failure, not "not fitted"
                                                 * 컨트롤러가 명령을 전혀 받지 않으면 미장착이 아니라 실패로 처리한다. */
    CHECK(probe_result() == KW_ETIMEOUT);
    power_on();
    mmcclk_refuse[0] = KW_EIO;
    CHECK(probe_result() == KW_EIO);
    power_on();
    mmcclk_refuse[1] = KW_EIO;
    CHECK(probe_result() == KW_EIO);
}

static void test_interrupts(void)
{
    uint32_t isr;

    power_on();
    start_attached();
    isr = kw_stub_isr_count();
    common_cases();
    CHECK(kw_stub_isr_count() > isr + 1000u && kw_drv_irq_missed == 0u);
}

/* The line of the device is dead. A command alone is found finished by the last look; data is not.
 * 장치의 선이 동작하지 않는다. 명령만 있으면 마지막 확인에서 완료를 찾지만 데이터는 그렇지 않다. */
static void test_no_interrupt(void)
{
    uint64_t t;

    power_on();
    start_attached();
    kw_arch_irq_disable(KW_DT_EMMC_IRQ);
    CHECK(walk_cmd(DEV, 13, WALK_RCA, KW_MMC_RSP_R1) == KW_OK && kw_drv_irq_missed == 1u);
    t = kw_sim_time_us();
    CHECK(walk_data(DEV, 18, 0, KW_MMC_DATA_READ, raw_in + 1, 64, 300) == KW_ETIMEOUT && walk_req.err == KW_MMC_ERR_HOST);
    CHECK(kw_sim_time_us() - t >= 310000u && is_clean());
    CHECK(kw_arch_irq_enable(KW_DT_EMMC_IRQ, 2) == KW_OK);
    CHECK(walk_settle(DEV) == KW_OK);
    round_trip(DEV, 90, 4);
    kw_drv_irq_missed = 0;
    no_violations();
}

static void test_suspend(void)
{
    uint32_t i, live;

    power_on();
    start_attached();
    live = kw_sim_dma_live();
    CHECK(live == ((CFG->flags & DW_MSHC_F_INTERNAL_DMA) != 0u ? 1u : 0u));
    for (i = 0; i < 3u; i++) {
        CHECK(kw_pm_suspend() == KW_OK);
        CHECK(kw_dev_state(DEV) == KW_DEV_SUSPENDED && DATA->host.card.state == KW_EMMC_ST_NONE);
        CHECK(DEV->drv->isr(DEV) == 0 && seen.clock_off == 0u);   /* delayed until after clock gating
             * 클록 차단 뒤까지 늦춘다. */
        CHECK(dw_mshc_model_hz(&dw_hw) == 0u && dw_hw.val[9] == 0u && mmcclk_on[0] == 0 && mmcclk_on[1] == 0);
        CHECK(kw_emmc_read(DEV, 0, 0, raw_in, 1) == KW_ENODEV && kw_sim_dma_live() == live);
        CHECK(kw_pm_resume() == KW_OK && kw_dev_is_ready(DEV) && mmcclk_on[0] == 1 && mmcclk_on[1] == 1);
        CHECK(dw_card.hz == CFG->max_hz && kw_sim_dma_live() == live);
        round_trip(DEV, 20u + i, 1);
    }
    /* remove() while everything runs, and again behind a resume() that failed: nothing is switched off twice.
     * 모두 실행 중일 때와 resume() 실패 뒤에 remove()를 호출한다. 어느 것도 두 번 끄지 않는다. */
    CHECK(kw_pm_suspend() == KW_OK);
    dw_hw.fault.drops = 0xFFFFFFFFu;
    CHECK(kw_pm_resume() != KW_OK && !kw_dev_is_ready(DEV));
    CHECK(mmcclk_on[0] == 0 && mmcclk_on[1] == 0 && kw_sim_dma_live() == 0u);
    life_remove(DEV);
    CHECK(mmcclk_on[0] == 0 && mmcclk_on[1] == 0 && kw_sim_dma_live() == 0u);
    no_violations();
    power_on();
    start_attached();
    life_remove(DEV);
    CHECK(mmcclk_on[0] == 0 && mmcclk_on[1] == 0 && kw_sim_dma_live() == 0u && dw_mshc_model_hz(&dw_hw) == 0u);
    CHECK(DATA->host.card.state == KW_EMMC_ST_NONE && is_clean());
    no_violations();
}

/* A caller that may not block is refused before anything is sent.
 * 블록될 수 없는 호출자는 아무것도 보내기 전에 거부한다. */
static void test_masked_caller(void)
{
    uint32_t key, issued;
    int r, q;

    power_on();
    start_attached();
    issued = dw_hw.issued;
    key = kw_irq_lock();
    r = kw_emmc_read(DEV, 0, 0, raw_in, 1);
    q = kw_emmc_quiesce(DEV);
    kw_irq_unlock(key);
    CHECK(r == KW_EISR && q == KW_EISR && dw_hw.issued == issued && DATA->host.card.state == KW_EMMC_ST_READY);
    no_violations();
}

static void test_consumer(void)
{
    const uint32_t *cid = emmc_card_cid(&dw_card);
    struct kw_emmc_info info;

    power_on();
    start_attached();
    CHECK(kw_emmc_get_info(DEV, &info) == KW_OK);
    CHECK(info.cid[3] == cid[3] && info.cid[2] == cid[2] && info.cid[1] == cid[1] && info.cid[0] == (cid[0] & 0xFFFFFF00u));
    fill(raw_out + 1, 4000, NBLK);
    memset(raw_in, 0, sizeof raw_in);
    CHECK(kw_emmc_write(DEV, 0, 4000, raw_out + 1, NBLK) == KW_OK && on_medium(4000, NBLK));
    CHECK(kw_emmc_read(DEV, 0, 4000, raw_in + 1, NBLK) == KW_OK && same(raw_in + 1, 4000, NBLK));
    memset(raw_in, 0, sizeof raw_in);
    CHECK(kw_emmc_read(DEV, 0, 4000, raw_in, NBLK) == KW_OK && same(raw_in, 4000, NBLK));
    CHECK(kw_sim_dma_live() == ((CFG->flags & DW_MSHC_F_INTERNAL_DMA) != 0u ? 1u : 0u));
    no_violations();
}

#if KW_CFG_MMC_DMA
static void dma_trip(uint32_t block, uint32_t n)
{
    const uint32_t words = dw_hw.pio_words, blocks = dw_hw.dma_blocks;
    uint32_t i, want = (n + 7u) / 8u, wrong = 0;

    fill(raw_in, block, n);
    CHECK(walk_rw(DEV, sector, block, raw_in, n, KW_MMC_DATA_WRITE) == KW_OK && on_medium(block, n));
    memset(raw_in, 0, sizeof raw_in);
    CHECK(walk_rw(DEV, sector, block, raw_in, n, KW_MMC_DATA_READ) == KW_OK && same(raw_in, block, n));
    CHECK(dw_hw.pio_words == words && dw_hw.dma_blocks == blocks + 2u * n && dw_hw.ndesc == want);
    for (i = 0; i < want && i < 16u; i++) {
        wrong += dw_hw.des0[i] != (want == 1u ? 0x8000000Cu : i == 0u ? 0x8000001Au : i + 1u < want ? 0x80000012u : 0x80000004u);
        wrong += dw_hw.des1[i] != (i + 1u < want ? 4096u : 512u * n - 4096u * i);
    }
    CHECK(wrong == 0u && is_clean() && kw_sim_dma_live() == 1u);
}

static void test_dma(void)
{
    static const uint32_t counts[] = { 1, 7, 8, 9, 16, 63, 64 };
    uint32_t i, words, blocks;

    power_on();
    start_attached();
    for (i = 0; i < sizeof counts / sizeof counts[0]; i++)
        dma_trip(5000u + 100u * i, counts[i]);
    CHECK(seen.bmod == 0x82u);                              /* enabled, with bursts of a fixed length
                                                             * 고정 길이 버스트로 활성화한다. */
    dw_hw.idsts = 0x014u;                                   /* left by whoever used the internal DMA before: no error of this one
                                                             * 앞서 내부 DMA를 쓴 쪽이 남긴 값이다. 이번 작업의 오류가 아니다. */
    dma_trip(5000u, 9);
    /* A buffer that shares a line of the data cache with something else goes through the handler.
     * 데이터 캐시 라인을 다른 데이터와 공유하는 버퍼는 핸들러를 통해 처리한다. */
    words = dw_hw.pio_words;
    blocks = dw_hw.dma_blocks;
    fill(raw_out + KW_DMA_ALIGN / 2u, 6000, 3);
    CHECK(walk_rw(DEV, sector, 6000, raw_out + KW_DMA_ALIGN / 2u, 3, KW_MMC_DATA_WRITE) == KW_OK && on_medium(6000, 3));
    CHECK(dw_hw.pio_words == words + 3u * 128u && dw_hw.dma_blocks == blocks);
    CHECK(walk_data(DEV, 18, 0, KW_MMC_DATA_READ, raw_in, 65, 100) == KW_EINVAL);
    no_violations();
}

static void test_dma_errors(void)
{
    static const uint32_t rint[] = { 0x0080, 0x0200, 0x8000, 0x0040, 0x0100 };
    const uint32_t n = sizeof rint / sizeof rint[0];
    uint32_t i, resets;

    power_on();
    start_attached();
    for (i = 0; i < n + 2u; i++) {
        CHECK(walk_cmd(DEV, 23, 32, KW_MMC_RSP_R1) == KW_OK);
        if (i < n)
            dw_hw.fault.rint = rint[i];
        else if (i == n)
            dw_hw.fault.fbe = 1;
        else
            dw_hw.fault.no_own = 1;
        dw_hw.fault.rint_block = 3;
        seen.dma_resets = seen.reset_live = 0;
        CHECK(walk_data(DEV, 18, 0, KW_MMC_DATA_READ, raw_in, 32, 2000) != KW_OK && walk_req.err != 0u);
        if (i >= n)
            CHECK(walk_req.err == KW_MMC_ERR_FIFO);         /* found when the stopped clock is reported
                                                             * 클록 정지를 보고할 때 발견한다. */
        CHECK(seen.dma_resets != 0u && seen.reset_live == 2u && kw_sim_dma_live() == 1u && is_clean());
        kw_drv_udelay(1000u);                               /* a DMA that was not stopped would write now
                                                             * DMA가 멈추지 않았다면 지금 쓰게 된다. */
        while (walk_settle(DEV) != KW_OK && kw_sim_time_us() < 100000000u)
            ;
        dma_trip(5000, 16);
    }
    /* An error of the bus stops the internal DMA until the controller is reset. The controller may look idle all the same, and no
     * cause may tell of it: the whole block of the device is in the FIFO.
     * 버스 오류가 나면 컨트롤러를 리셋할 때까지 내부 DMA가 멈춘다. 장치의 한 블록 전체가 FIFO에 있으면 컨트롤러가 유휴
     * 상태처럼 보이고 이를 알려 주는 원인 비트가 없을 수 있다. */
    dw_hw.options |= DW_MODEL_FBE_IDLE;
    dw_hw.fifo_depth = 128;
    for (i = 0; i < 2u; i++) {
        dw_hw.fault.fbe = 1;
        resets = dw_hw.resets;
        CHECK(walk_data(DEV, 17, 0, KW_MMC_DATA_READ, raw_in, 1, 100) == KW_ETIMEOUT && walk_req.err == KW_MMC_ERR_HOST);
        CHECK(dw_hw.resets == resets + 1u && dw_mshc_model_hz(&dw_hw) == CFG->max_hz && is_clean());
        dma_trip(5000, i == 0u ? 1 : 16);
        dw_card.fault.rsp_crc_cmd = 0;                      /* any other error leaves the controller running
                                                             * 다른 오류에서는 컨트롤러가 계속 동작한다. */
        CHECK(walk_cmd(DEV, 13, WALK_RCA, KW_MMC_RSP_R1) == KW_EIO && dw_hw.resets == resets + 1u);
    }
    no_violations();
}

/* The memory side of a transfer (kw/guard.h). The limit of a request is overwritten: the descriptors do not reach as far as the
 * request, and the controller never hears of it. A buffer that is no RAM of the bus master goes through the handler. A read into
 * the running firmware is refused by the subsystem before any command.
 * 전송의 메모리 쪽 검사다(kw/guard.h). 요청 한도를 덮어쓰면 디스크립터가 요청 끝까지 닿지 않아 컨트롤러에 전달되지 않는다.
 * 버스 마스터의 RAM에 없는 버퍼는 핸들러로 처리한다. 실행 중인 펌웨어 영역으로 읽어 들이는 요청은 명령을 보내기 전에
 * 서브시스템이 거부한다. */
static void test_dma_guard(void)
{
    static uint8_t wide[(DW_MSHC_DESCS + 1u) * 4096u] __attribute__((aligned(4096)));
    static struct kw_sim_ram ram;
    const uint16_t max = (uint16_t)(DW_MSHC_DESCS * 4096u / 512u);
    struct kw_guard_trip t;
    uint32_t events, words, n, i;

    power_on();
    start_attached();
    CHECK(DATA->host.max_blocks == max);
    dma_trip(5000, 16);
    events = dw_card.nlog;
    for (i = 0; i < 2u; i++) {
        n = i == 0u ? max + 1u : max + 8u;
        DATA->host.max_blocks = 0xFFFFu;
        CHECK(walk_data(DEV, i == 0u ? 18 : 25, 0, i == 0u ? KW_MMC_DATA_READ : KW_MMC_DATA_WRITE, wide, n, 100) == KW_EGUARD);
        CHECK(walk_req.err == KW_MMC_ERR_HOST && walk_req.resp[0] == 0u && dw_card.nlog == events && kw_sim_dma_live() == 1u);
        kw_guard_get(&t);
        CHECK(t.trips == i + 1u && t.site == KW_GUARD_SITE_MMC_HOST && t.start == max * 512u && t.count == (max + 1u) * 512u);
        DATA->host.max_blocks = max;
        dma_trip(5000, 16);                                 /* nothing is left of it / 아무것도 남지 않았다. */
        events = dw_card.nlog;
    }
    fill(raw_out, 7000, 8);
    CHECK(walk_rw(DEV, sector, 7000, raw_out, 8, KW_MMC_DATA_WRITE) == KW_OK);
    ram = (struct kw_sim_ram){ (uintptr_t)wide, 2048u };    /* half of what follows / 뒤에 오는 것의 절반 */
    kw_sim_dma_ram(&ram, 1u);
    words = dw_hw.pio_words;
    CHECK(kw_emmc_read(DEV, 0, 7000, wide, 8) == KW_OK && same(wide, 7000, 8) && dw_hw.pio_words == words + 8u * 128u);
    CHECK(kw_emmc_read(DEV, 0, 7000, wide, 4) == KW_OK && same(wide, 7000, 4) && dw_hw.pio_words == words + 8u * 128u);
    kw_sim_dma_code(wide, wide + 512);
    CHECK(kw_emmc_read(DEV, 0, 7000, wide, 4) == KW_OK && dw_hw.pio_words == words + 12u * 128u);
    kw_guard_code[0] = (uintptr_t)wide + 4096u;
    kw_guard_code[1] = (uintptr_t)wide + 8192u;
    memset(wide, 0x5A, sizeof wide);
    events = dw_card.nlog;
    for (i = 1024u; i < 8192u; i += 2048u)                  /* 4 KiB that end in the code, lie in it, begin in it
                                                             * 4 KiB 영역의 끝이 코드에 있거나 전체가 코드 안에 있거나 시작이
                                                             * 코드에 있는 경우 */
        CHECK(kw_emmc_read(DEV, 0, 7000, wide + i, 8) == KW_EINVAL);
    CHECK(dw_card.nlog == events && wide[4096] == 0x5A && wide[8191] == 0x5A);
    CHECK(kw_emmc_read(DEV, 0, 7000, wide, 8) == KW_OK && kw_emmc_read(DEV, 0, 7000, wide + 8192, 8) == KW_OK);
    CHECK(wide[4096] == 0x5A && wide[8191] == 0x5A);
    kw_guard_code[0] = (uintptr_t)DEV;                      /* the constants of the firmware: a call that moves nothing names one
                                                             * 펌웨어의 상수 하나를 데이터 이동이 없는 호출에서 지정한다. */
    kw_guard_code[1] = (uintptr_t)(DEV + 1);
    CHECK(kw_emmc_sync(DEV) == KW_OK);
    kw_guard_code[0] = kw_guard_code[1] = 0u;
    no_violations();
}

/* A controller whose DMA has 64-bit descriptors: the driver leaves it alone.
 * DMA가 64비트 디스크립터를 쓰는 컨트롤러에서는 드라이버가 DMA를 그대로 둔다. */
static void test_dma_64bit(void)
{
    power_on();
    dw_hw.options = DW_MODEL_IDMAC64;
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(DEV) && (DATA->host.caps & KW_MMC_CAP_DMA) == 0u);
    CHECK(DATA->host.max_blocks == 256u && kw_sim_dma_live() == 0u);
    round_trip(DEV, 30, 5);
    CHECK(dw_hw.dma_blocks == 0u);
    no_violations();
}
#endif
#endif /* MMC_TEST_ATTACHED / MMC_TEST_ATTACHED 설정 끝 */

KW_TESTS_BEGIN
    KW_TEST(test_command_words)
    KW_TEST(test_bad_requests)
    KW_TEST(test_long_response)
    KW_TEST(test_ios)
    KW_TEST(test_hw_reset)
    KW_TEST(test_stuck_device)
    KW_TEST(test_polled)
    KW_TEST(test_fifo_depths)
    KW_TEST(test_versions)
#if MMC_TEST_ATTACHED
    KW_TEST(test_probe)
    KW_TEST(test_probe_fails)
    KW_TEST(test_interrupts)
    KW_TEST(test_no_interrupt)
    KW_TEST(test_suspend)
    KW_TEST(test_masked_caller)
    KW_TEST(test_consumer)
#if KW_CFG_MMC_DMA
    KW_TEST(test_dma)
    KW_TEST(test_dma_errors)
    KW_TEST(test_dma_64bit)
    KW_TEST(test_dma_guard)
#endif
#endif
KW_TESTS_END

int main(void)
{
    unsigned i;
    int before;

    for (i = 0; i < kw_ntests; i++) {
        before = kw_test_failures;
        kw_tests[i].fn();
        if (kw_test_failures != before)
            printf("  in %s; last violation: %s; the device: %s\n", kw_tests[i].name, kw_sim_last_violation(),
                   dw_card.what != NULL ? dw_card.what : "none");
    }
    printf("1 cores, %d checks, %d failures\n", kw_test_checks, kw_test_failures);
    return kw_test_failures != 0;
}

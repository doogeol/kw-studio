/* Driver dwcmshc against the register model, below the eMMC subsystem: the test brings the controller up with dwcmshc_hw_init(),
 * calls the operations of its table and plays the protocol itself. The interrupt line is off, so every request polls the
 * handler. On the stand-in of the kernel, deterministic.
 *
 * MMC_TEST_ATTACHED=1 adds the cases that need the protocol of subsys/emmc: a probe that ends with an attached device. */
#include <stdio.h>
#include <string.h>
#include <kw/drivers/clock.h>
#include <kw/emmc.h>
#include "kw_stub_kernel.h"
#include "kw_test.h"
#include "sdhci_fixture.h"

#ifndef MMC_TEST_ATTACHED
#define MMC_TEST_ATTACHED 0
#endif

int kw_test_checks, kw_test_failures;

void kw_test_fail(const char *file, int line, const char *condition)
{
    kw_test_failures++;
    printf("  FAIL %s:%d: %s\n", file, line, condition);
}

/* The host with a configuration that a test may change: another board, the same data and state. */
static struct dwcmshc_cfg cfg;
static struct kw_device dev;
static struct dwcmshc_data *d;
static uint8_t out[256u * 512u + 8u], in[256u * 512u + 8u];

#if !MMC_TEST_ATTACHED
/* The end of a probe without the subsystem: nothing is found, and no command has been sent before the first one of a test. */
int kw_emmc_attach(const struct kw_device *host) { (void)host; return KW_ENODEV; }
int kw_emmc_detach(const struct kw_device *host, int park) { (void)host; (void)park; return KW_OK; }
#endif

/* The chip has booted and no device was found. */
static void boot(char part, void (*adjust)(struct kw_sim_model_cfg *c))
{
    sdhci_world(part, adjust);
    kw_stub_reset();
    kw_drv_irq_missed = 0;
    card.fault.absent = 1;
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
#if MMC_TEST_ATTACHED
    CHECK(kw_dev_init(1) <= 1 && !kw_dev_is_ready(HOST));       /* the subsystem calls a controller that is stuck a failure */
#else
    CHECK(kw_dev_init(1) == 0 && !kw_dev_is_ready(HOST));       /* "not fitted" is no failure ... */
#endif
    CHECK(sdhci_clocks() == 0u && kw_sim_dma_live() == 0u);     /* ... and leaves nothing on */
    card.fault.absent = 0;
    memset(HOST->data, 0, sizeof(struct dwcmshc_data));
    d = HOST->data;
    memcpy(&cfg, HOST->cfg, sizeof cfg);
    dev = kw_dev_emmc0;
    dev.cfg = &cfg;
    CHECK(kw_clk_enable(&cfg.res.clk) == KW_OK && kw_clk_enable(&cfg.clk_core) == KW_OK);
    kw_mmc_host_init(&dev);
    d->host.f_max = cfg.max_hz;
    d->host.max_blocks = 256;
    emmc_card_log_clear(&card);
    memset(hw.log, 0, sizeof hw.log);
    hw.nlog = hw.vendor_writes = 0;
    hw.resets[1] = hw.resets[2] = hw.rst_pulses = 0;
}

static void up(char part, void (*adjust)(struct kw_sim_model_cfg *c))
{
    boot(part, adjust);
    CHECK(dwcmshc_hw_init(&dev) == KW_OK);
}

static void attached(void)
{
    up('A', NULL);
    CHECK(sdhci_walk(&dev, 52000000, 8, KW_MMC_TIMING_HS) == KW_OK && (last.resp[0] >> 9 & 15u) == EMMC_TRAN);
}

/* The controller is idle and clean, as every request has to leave it. */
static int idle(void)
{
    return (kw_reg_read32(BASE + SDH_PSTATE) & (SDH_PS_INHIBIT_CMD | SDH_PS_INHIBIT_DAT)) == 0u &&
           kw_reg_read16(BASE + SDH_NIS) == 0u && kw_reg_read16(BASE + SDH_EIS) == 0u && kw_reg_read16(BASE + SDH_NSIG) == 0u &&
           kw_reg_read16(BASE + SDH_ESIG) == 0u && d->req == NULL && d->phase == 0u && !kw_sim_irq_level(6);
}
#define CLEAN() CHECK(sdhci_violations() == 0u && kw_sim_dma_live() == 0u)

/* ---- the writes of the driver to one register ---- */
static uint32_t wrote[32], nwrote, watched;
static void watch(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width;
    if (is_write && addr == BASE + watched && nwrote < 32u)
        wrote[nwrote++] = value;
}
static void watch_writes(uint32_t off)
{
    watched = off;
    nwrote = 0;
    kw_sim_watch(watch, NULL);
}

/* ---- S1, the part below the protocol ---- */
static void test_bring_up(void)
{
    uint32_t caps;

    up('A', NULL);
    CHECK(hw.resets[0] == 2u && d->base_hz == OSC_HZ && d->vendor == 0x500u && d->host.actual_hz == 0u);
    caps = kw_reg_read16(BASE + SDH_NIE) | (uint32_t)kw_reg_read16(BASE + SDH_EIE) << 16;
    CHECK(caps == 0x027F0033u);
    CHECK(kw_reg_read8(BASE + SDH_PWR) == 0x0Fu && kw_reg_read8(BASE + SDH_TOUT) == 0x0Eu && kw_reg_read8(BASE + SDH_HC1) == 0u);
    CHECK(kw_reg_read16(BASE + SDH_CLK) == 0u && idle());
    /* Internal clock first, card clock when it is stable. */
    watch_writes(SDH_CLK);
    CHECK(sdhci_ios(&dev, 400000, 1, KW_MMC_TIMING_LEGACY) == KW_OK);
    kw_sim_watch(NULL, NULL);
    CHECK(nwrote == 4u && wrote[0] == 0u && wrote[1] == 0u && wrote[2] == 0xFA01u && wrote[3] == 0xFA05u);
    CHECK(d->host.actual_hz == 400000u && dwcmshc_model_sd_hz(&hw) == 400000u);
    /* Repeatable from any state. */
    CHECK(dwcmshc_hw_init(&dev) == KW_OK && d->host.actual_hz == 0u && dwcmshc_model_sd_hz(&hw) == 0u && idle());
    CLEAN();
}

static void no_ip(struct kw_sim_model_cfg *c) { c->param[DWCMSHC_P_VERSION] = 0; }
static void floating_ip(struct kw_sim_model_cfg *c) { c->param[DWCMSHC_P_VERSION] = 0xFFFF; }
static void test_no_controller(void)
{
    boot('A', no_ip);
    CHECK(dwcmshc_hw_init(&dev) == KW_ENODEV);
    boot('A', floating_ip);
    CHECK(dwcmshc_hw_init(&dev) == KW_ENODEV);
    boot('A', NULL);
    hw.fault.reset_stuck = 1;
    CHECK(dwcmshc_hw_init(&dev) == KW_ETIMEOUT);
    CHECK(kw_reg_read8(BASE + SDH_PWR) == 0u);
    CLEAN();
}

/* ---- S2 ---- */
/* The Command register of every command of the subsystem. CMD5, 6, 12 and 38 carry "48 bits", not "48 bits with busy". */
static void test_command_words(void)
{
    static const struct { uint8_t opcode; uint8_t flags; uint16_t cmd; uint32_t arg; } t[] = {
        { 13, R1, 0x0D1A, RCA },
        { 8, R1 | KW_MMC_DATA_READ, 0x083A, 0 },
        { 17, R1 | KW_MMC_DATA_READ, 0x113A, 0 },
        { 24, R1 | KW_MMC_DATA_WRITE, 0x183A, 0 },
        { 23, R1, 0x171A, 1 },
        { 25, R1 | KW_MMC_DATA_WRITE, 0x193A, 0 },
        { 35, R1, 0x231A, 0 },
        { 36, R1, 0x241A, 0 },
        { 38, KW_MMC_RSP_R1B, 0x261A, 1 },
        { 18, R1 | KW_MMC_DATA_READ, 0x123A, 0 },       /* open-ended: the device waits for CMD12 */
        { 12, KW_MMC_RSP_R1B, 0x0C1A, 0 },
        { 6, KW_MMC_RSP_R1B, 0x061A, 0x03B70200 },
        { 7, KW_MMC_RSP_NONE, 0x0700, 0 },
        { 9, KW_MMC_RSP_R2, 0x0909, RCA },
        { 5, KW_MMC_RSP_R1B, 0x051A, RCA | 0x8000 },
    };
    static const uint16_t walk[] = { 0x0000, 0x0102, 0x0209, 0x031A, 0x071A, 0x061A, 0x061A, 0x0D1A };
    uint32_t i, data, mode, n;

    attached();
    CHECK(hw.nlog == sizeof walk / sizeof walk[0]);
    for (i = 0; i < sizeof walk / sizeof walk[0]; i++)
        CHECK(hw.log[i].xfer == (uint32_t)walk[i] << 16);
    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        data = t[i].flags & (KW_MMC_DATA_READ | KW_MMC_DATA_WRITE);
        n = hw.nlog;
        CHECK(sdhci_data(&dev, t[i].opcode, t[i].arg, t[i].flags, in, 1) == KW_OK && last.err == 0u);
        mode = data == KW_MMC_DATA_READ ? 0x0010u : 0u;
        CHECK(hw.nlog == n + 1u && hw.log[n].xfer == ((uint32_t)t[i].cmd << 16 | mode) && hw.log[n].arg == t[i].arg);
        CHECK(hw.log[n].nie == 0x0033u && hw.log[n].nsig == 0x0033u && hw.log[n].esig == hw.log[n].eie);
        CHECK(hw.log[n].eie == (data == KW_MMC_DATA_WRITE ? 0x026Fu : 0x027Fu));
        CHECK(idle());
        sdhci_settle(&dev);
    }
    CLEAN();
    /* Several blocks. */
    attached();
    sdhci_fill(out, 3, 1);
    CHECK(sdhci_blocks(&dev, KW_MMC_DATA_WRITE, 8, out, 3) == KW_OK);
    n = hw.nlog;
    CHECK(sdhci_blocks(&dev, KW_MMC_DATA_READ, 8, in, 3) == KW_OK && sdhci_same(in, 3, 1));
    CHECK(hw.log[n - 1u].xfer == 0x193A0022u && hw.log[n + 1u].xfer == 0x123A0032u);
    CHECK(hw.log[n + 1u].blksz == 512u && hw.log[n + 1u].blkcnt == 3u);
    CLEAN();
}

/* Right behind a failed command the level of DAT0 is the true one, though the reset of the lines spoils it for a while. */
static void test_level_after_error(void)
{
    attached();
    card.fault.busy_us = 5000;
    card.fault.rsp_crc_cmd = 0;
    CHECK(sdhci_cmd(&dev, 6, 0x03AF0100u, KW_MMC_RSP_R1B) == KW_EIO && kw_mmc_card_busy(&dev) == 1);
    sdhci_settle(&dev);
    card.fault.silent_cmd = 0;
    CHECK(sdhci_cmd(&dev, 13, RCA, R1) == KW_ETIMEOUT && kw_mmc_card_busy(&dev) == 0);
    CLEAN();
}

/* ---- S3, the part below the protocol ---- */
static void test_long_response(void)
{
    uint32_t i;

    up('A', NULL);
    for (i = 0; i < 4u; i++) {
        emmc_card_cid(&card)[i] = 0x01234567u * (i + 1u) ^ 0x89ABCDEFu;
        emmc_card_csd(&card)[i] ^= 0x00F00000u >> i;
    }
    CHECK(sdhci_ios(&dev, 400000, 1, KW_MMC_TIMING_LEGACY) == KW_OK);
    kw_drv_udelay(1000u);
    CHECK(sdhci_cmd(&dev, 0, 0, KW_MMC_F_INIT) == KW_OK);
    CHECK(sdhci_cmd(&dev, 1, 0x40FF8080u, KW_MMC_RSP_R3) == KW_OK && last.resp[0] == 0xC0FF8080u);
    CHECK(sdhci_cmd(&dev, 2, 0, KW_MMC_RSP_R2) == KW_OK);
    CHECK((last.resp[0] ^ emmc_card_cid(&card)[0]) >> 8 == 0u);         /* bits 7:0 are not defined */
    CHECK(memcmp(&last.resp[1], emmc_card_cid(&card) + 1, 12) == 0);
    CHECK(sdhci_cmd(&dev, 3, RCA, R1) == KW_OK && sdhci_cmd(&dev, 9, RCA, KW_MMC_RSP_R2) == KW_OK);
    CHECK((last.resp[0] ^ emmc_card_csd(&card)[0]) >> 8 == 0u && memcmp(&last.resp[1], emmc_card_csd(&card) + 1, 12) == 0);
    CLEAN();
}

/* ---- S4 ---- */
static void need_pll(struct kw_sim_model_cfg *c) { c->param[DWCMSHC_P_FLAGS] = DWCMSHC_PF_NEED_PLL; }
static void set_core(uint32_t divide) { clk_reg_model_set(&clk, 0x04, divide - 1u); }
static void test_divider(void)
{
    static const struct { uint32_t div, hz, real, reg; } t[] = {
        { 1, 400000, 400000, 0xFA05 },          /* 200 MHz / (2 x 250) */
        { 1, 200000, 200000, 0xF445 },          /* 2 x 500: bits 9:8 of the divider */
        { 1, 52000000, 50000000, 0x0205 },
        { 1, 26000000, 25000000, 0x0405 },
        { 1, 100000000, 100000000, 0x0105 },
        { 4, 400000, 396825, 0x3F05 },          /* 50 MHz / (2 x 63): never faster than asked for */
        { 4, 52000000, 50000000, 0x0005 },
        { 4, 50000000, 50000000, 0x0005 },
        { 4, 49999999, 25000000, 0x0105 },
    };
    struct kw_mmc_ios off = { .clock_hz = 400000, .bus_width = 1, .power = KW_MMC_POWER_OFF };
    uint32_t i;

    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        boot('A', NULL);
        set_core(t[i].div);
        CHECK(dwcmshc_hw_init(&dev) == KW_OK && d->base_hz == OSC_HZ / t[i].div);
        CHECK(sdhci_ios(&dev, t[i].hz, 1, KW_MMC_TIMING_LEGACY) == KW_OK && d->host.actual_hz == t[i].real);
        CHECK(dwcmshc_model_sd_hz(&hw) == t[i].real && (dwcmshc_model_get(&hw, SDH_CLK, 2) & ~SDH_CLK_STABLE) == t[i].reg);
    }
    /* Slower than the divider can make; stopped; without power and back. */
    up('A', NULL);
    CHECK(sdhci_ios(&dev, 97000, 1, KW_MMC_TIMING_LEGACY) == KW_EINVAL);
    CHECK(d->host.actual_hz == 0u && dwcmshc_model_sd_hz(&hw) == 0u);
    CHECK(sdhci_ios(&dev, 98000, 1, KW_MMC_TIMING_LEGACY) == KW_OK && d->host.actual_hz <= 98000u);
    CHECK(sdhci_ios(&dev, 0, 1, KW_MMC_TIMING_LEGACY) == KW_OK && d->host.actual_hz == 0u && dwcmshc_model_sd_hz(&hw) == 0u);
    CHECK(kw_mmc_set_ios(&dev, &off) == KW_OK && kw_reg_read8(BASE + SDH_PWR) == 0u && kw_reg_read16(BASE + SDH_CLK) == 0u);
    CHECK(sdhci_ios(&dev, 400000, 1, KW_MMC_TIMING_LEGACY) == KW_OK && kw_reg_read8(BASE + SDH_PWR) == cfg.power_ctl);
    CHECK(dwcmshc_model_sd_hz(&hw) == 400000u);
    /* An internal clock that never gets stable. */
    hw.fault.clock_stuck = 1;
    CHECK(sdhci_ios(&dev, 400000, 1, KW_MMC_TIMING_LEGACY) == KW_ETIMEOUT && d->host.actual_hz == 0u);
    CHECK((kw_reg_read16(BASE + SDH_CLK) & SDH_CLK_SD_EN) == 0u);
    /* The rate of the input is not known. */
    cfg.clk_core = (struct kw_clk_ref){ NULL, 0 };
    CHECK(dwcmshc_hw_init(&dev) == KW_EINVAL);
    CLEAN();
}

static void test_clock_of_the_chip(void)
{
    /* PLL Enable between the two waits, and the card clock after them. */
    boot('A', need_pll);
    cfg.flags |= DWCMSHC_F_PLL_EN;
    CHECK(dwcmshc_hw_init(&dev) == KW_OK);
    watch_writes(SDH_CLK);
    CHECK(sdhci_ios(&dev, 400000, 1, KW_MMC_TIMING_LEGACY) == KW_OK);
    kw_sim_watch(NULL, NULL);
    CHECK(nwrote == 5u && wrote[2] == 0xFA01u && wrote[3] == 0xFA09u && wrote[4] == 0xFA0Du);
    CHECK(sdhci_walk(&dev, 52000000, 8, KW_MMC_TIMING_HS) == KW_OK);
    CLEAN();
    /* The clock controller divides. */
    boot('A', NULL);
    cfg.flags |= DWCMSHC_F_CLK_PROVIDER;
    CHECK(dwcmshc_hw_init(&dev) == KW_OK);
    CHECK(sdhci_ios(&dev, 400000, 1, KW_MMC_TIMING_LEGACY) == KW_OK && d->host.actual_hz == 400000u);
    CHECK(clk_reg_model_get(&clk, 0x04) == 499u && (kw_reg_read16(BASE + SDH_CLK) & 0xFFC0u) == 0u);
    CHECK(sdhci_walk(&dev, 52000000, 8, KW_MMC_TIMING_HS) == KW_OK && d->host.actual_hz == 50000000u);
    CHECK(clk_reg_model_get(&clk, 0x04) == 3u && dwcmshc_model_sd_hz(&hw) == 50000000u);
    CHECK(sdhci_ios(&dev, 100000, 1, KW_MMC_TIMING_LEGACY) == KW_EINVAL && d->host.actual_hz == 0u);
    CLEAN();
}

/* ---- S5 ---- */
static void area_at_180(struct kw_sim_model_cfg *c)
{
    c->param[DWCMSHC_P_VENDOR] = 0x180;
    c->param[DWCMSHC_P_FLAGS] = DWCMSHC_PF_NO_RST;
}
static void no_area(struct kw_sim_model_cfg *c) { c->param[DWCMSHC_P_VENDOR] = 0; }
static void no_pointer(struct kw_sim_model_cfg *c) { c->param[DWCMSHC_P_FLAGS] = DWCMSHC_PF_NO_POINTER; }
static void test_vendor_area(void)
{
    boot('A', NULL);
    cfg.flags &= (uint8_t)~DWCMSHC_F_CARD_IS_EMMC;
    CHECK(dwcmshc_hw_init(&dev) == KW_OK && hw.vendor_writes == 0u);
    up('A', NULL);
    CHECK(dwcmshc_model_get(&hw, 0x52C, 2) == 0x0001u && hw.vendor_writes == 2u);
    /* The pulse: high, driven, low, high; the bit for the kind of card stays. */
    watch_writes(0x52C);
    CHECK(sdhci_ios(&dev, 400000, 1, KW_MMC_TIMING_LEGACY) == KW_OK && kw_mmc_hw_reset(&dev) == KW_OK);
    kw_sim_watch(NULL, NULL);
    CHECK(nwrote == 3u && wrote[0] == 0x000Du && wrote[1] == 0x0009u && wrote[2] == 0x000Du && hw.rst_pulses == 1u);
    CHECK(sdhci_cmd(&dev, 0, 0, KW_MMC_F_INIT) == KW_OK && card.log[card.nlog - 2u].what == EMMC_EV_RST_N);
    cfg.flags &= (uint8_t)~DWCMSHC_F_HW_RESET;
    CHECK(kw_mmc_hw_reset(&dev) == KW_ENOTSUP && hw.rst_pulses == 1u);
    CLEAN();

    boot('A', area_at_180);
    CHECK(dwcmshc_hw_init(&dev) == KW_OK && d->vendor == 0x180u && dwcmshc_model_get(&hw, 0x1AC, 2) == 0x0001u);
    CHECK(sdhci_walk(&dev, 52000000, 8, KW_MMC_TIMING_HS) == KW_OK);
    CLEAN();

    boot('A', no_area);                         /* a write to 0x500 would be a violation */
    CHECK(dwcmshc_hw_init(&dev) == KW_OK && d->vendor == 0u && hw.vendor_writes == 0u && kw_mmc_hw_reset(&dev) == KW_ENOTSUP);
    CHECK(sdhci_walk(&dev, 52000000, 8, KW_MMC_TIMING_HS) == KW_OK);
    CLEAN();

    boot('A', no_pointer);                      /* the board states what the hardware does not */
    cfg.vendor_base = 0x500;
    CHECK(dwcmshc_hw_init(&dev) == KW_OK && d->vendor == 0x500u && dwcmshc_model_get(&hw, 0x52C, 2) == 0x0001u);
    CLEAN();
}

/* ---- S6 ---- */
static void pin_open(struct kw_sim_model_cfg *c) { c->param[DWCMSHC_P_FLAGS] = DWCMSHC_PF_PIN_OPEN; }
static void test_card_detect(void)
{
    uint64_t t;

    up('A', pin_open);
    CHECK(sdhci_ios(&dev, 400000, 1, KW_MMC_TIMING_LEGACY) == KW_OK);
    t = kw_sim_time_us();
    CHECK(sdhci_cmd(&dev, 0, 0, KW_MMC_F_INIT) == KW_ETIMEOUT && last.err == KW_MMC_ERR_HOST);
    CHECK(kw_sim_time_us() - t >= 10000u && kw_sim_time_us() - t < 11000u && idle() && card.commands[0] == 0u);
    boot('A', pin_open);
    cfg.flags |= DWCMSHC_F_FORCE_CD;
    CHECK(dwcmshc_hw_init(&dev) == KW_OK && kw_reg_read8(BASE + SDH_HC1) == 0xC0u);
    CHECK(sdhci_walk(&dev, 52000000, 8, KW_MMC_TIMING_HS) == KW_OK && kw_reg_read8(BASE + SDH_HC1) == 0xE4u);
    CLEAN();
}

/* ---- S7 ---- */
static void test_inhibit(void)
{
    uint32_t n;
    uint64_t t;

    attached();
    n = hw.nlog;
    hw.fault.inhibit_stuck = 1;
    t = kw_sim_time_us();
    CHECK(sdhci_cmd(&dev, 13, RCA, R1) == KW_ETIMEOUT && last.err == KW_MMC_ERR_HOST && last.resp[0] == 0u);
    CHECK(kw_sim_time_us() - t >= 10000u && hw.nlog == n && hw.resets[1] == 1u && hw.resets[2] == 1u);
    CHECK(d->host.irq_lock.locked == 0u);
    hw.fault.inhibit_stuck = 0;
    CHECK(sdhci_cmd(&dev, 13, RCA, R1) == KW_OK && idle());
    /* The data lines are taken, here by a command that somebody launched with the busy check: CMD12 and CMD13 pass, a
     * transfer waits for its turn. */
    card.fault.busy_us = 5000;
    kw_reg_write32(BASE + SDH_ARG, 0x03B70200u);
    kw_reg_write32(BASE + SDH_XFER_CMD, 0x061B0000u);
    kw_drv_udelay(50);
    CHECK((kw_reg_read32(BASE + SDH_PSTATE) & 3u) == SDH_PS_INHIBIT_DAT && kw_mmc_card_busy(&dev) == 1);
    kw_reg_write16(BASE + SDH_NIS, 0x7FFFu);
    t = kw_sim_time_us();
    CHECK(sdhci_cmd(&dev, 13, RCA, R1) == KW_OK && kw_sim_time_us() - t < 100u);
    CHECK(sdhci_blocks(&dev, KW_MMC_DATA_READ, 0, in, 1) == KW_OK && kw_sim_time_us() - t > 4000u);
    CHECK(kw_mmc_card_busy(&dev) == 0);
    CLEAN();
}

/* ---- S9 ---- */
static void test_errors(void)
{
    /* cmd, data: what the hardware reports instead of the end of the command, or of the first block. */
    static const struct { uint16_t cmd, data; uint8_t err; int r; } t[] = {
        { 0x0001, 0, KW_MMC_ERR_RSP_TIMEOUT, KW_ETIMEOUT },
        { 0x0002, 0, KW_MMC_ERR_RSP_CRC, KW_EIO },
        { 0x0004, 0, KW_MMC_ERR_RSP_BAD, KW_EIO },
        { 0x0008, 0, KW_MMC_ERR_RSP_BAD, KW_EIO },
        { 0x0003, 0, KW_MMC_ERR_RSP_TIMEOUT | KW_MMC_ERR_RSP_CRC, KW_ETIMEOUT },        /* conflict on the CMD line */
        { 0, 0x0010, KW_MMC_ERR_DATA_TIMEOUT, KW_ETIMEOUT },
        { 0, 0x0020, KW_MMC_ERR_DATA_CRC, KW_EIO },
        { 0, 0x0040, KW_MMC_ERR_DATA_END, KW_EIO },
        { 0, 0x0200, KW_MMC_ERR_FIFO, KW_EIO },
    };
    uint32_t i, late;

    for (late = 0; late < 2u; late++)
        for (i = 0; i < sizeof t / sizeof t[0]; i++) {
            attached();
            hw.fault.complete_too = (uint8_t)late;
            hw.fault.force_cmd = t[i].cmd;
            hw.fault.force_data = t[i].data;
            CHECK(sdhci_blocks(&dev, KW_MMC_DATA_READ, 0, in, 1) == t[i].r && last.err == t[i].err);
            /* The status of the device is there if the response was good, although the data failed. */
            CHECK(last.resp[0] == (t[i].cmd != 0u ? 0u : 0x00000900u));
            CHECK(hw.resets[1] == 1u && hw.resets[2] == 1u && idle());
            sdhci_card_recover(&dev);
            CHECK(sdhci_blocks(&dev, KW_MMC_DATA_READ, 0, in, 1) == KW_OK && last.err == 0u);
            CLEAN();
        }

    /* The same from the device: commands ... */
    attached();
    card.fault.silent_cmd = 0;
    CHECK(sdhci_cmd(&dev, 13, RCA, R1) == KW_ETIMEOUT && last.err == KW_MMC_ERR_RSP_TIMEOUT && last.resp[0] == 0u && idle());
    card.fault.rsp_crc_cmd = 0;
    CHECK(sdhci_cmd(&dev, 13, RCA, R1) == KW_EIO && last.err == KW_MMC_ERR_RSP_CRC && last.resp[0] == 0u && idle());
    CHECK(sdhci_cmd(&dev, 9, RCA, KW_MMC_RSP_R2) == KW_ETIMEOUT);       /* illegal in this state: no answer */
    CHECK(sdhci_cmd(&dev, 13, RCA, KW_MMC_RSP_R2) == KW_EIO && last.err == KW_MMC_ERR_RSP_BAD);
    CHECK(sdhci_cmd(&dev, 13, RCA, R1) == KW_OK);
    /* ... and data, in the middle of several blocks. */
    card.fault.rd_crc_block = 2;
    CHECK(sdhci_blocks(&dev, KW_MMC_DATA_READ, 0, in, 4) == KW_EIO && last.err == KW_MMC_ERR_DATA_CRC && idle());
    sdhci_card_recover(&dev);
    card.fault.wr_crc_block = 1;
    CHECK(sdhci_blocks(&dev, KW_MMC_DATA_WRITE, 0, out, 4) == KW_EIO && last.err == KW_MMC_ERR_DATA_CRC && idle());
    sdhci_card_recover(&dev);
    sdhci_fill(out, 4, 9);
    CHECK(sdhci_blocks(&dev, KW_MMC_DATA_WRITE, 0, out, 4) == KW_OK && sdhci_blocks(&dev, KW_MMC_DATA_READ, 0, in, 4) == KW_OK);
    CHECK(sdhci_same(in, 4, 9));
    /* A data time-out beside "transfer complete" is no error. An end that is never reported is one. */
    hw.fault.tout_too = 1;
    CHECK(sdhci_blocks(&dev, KW_MMC_DATA_READ, 0, in, 4) == KW_OK && last.err == 0u);
    hw.fault.tout_too = 0;
    hw.fault.lost_xfer = 1;
    sdhci_limit_ms = 20;
    CHECK(sdhci_blocks(&dev, KW_MMC_DATA_READ, 0, in, 1) == KW_ETIMEOUT && last.err == KW_MMC_ERR_HOST);
    CHECK(last.resp[0] == 0x900u && idle());
    CLEAN();
}

static void test_arguments(void)
{
    static const struct { uint8_t flags; uint16_t blocks; } t[] = {
        { R1 | KW_MMC_DATA_READ | KW_MMC_DATA_WRITE, 1 }, { R1 | KW_MMC_DATA_READ, 0 }, { R1 | KW_MMC_DATA_WRITE, 0 },
        { R1 | KW_MMC_DATA_READ, 257 },
    };
    const struct kw_mmc_ios wide = { .clock_hz = 400000, .bus_width = 8, .power = KW_MMC_POWER_ON };
    uint32_t i, n;

    attached();
    n = hw.nlog;
    for (i = 0; i < sizeof t / sizeof t[0]; i++)
        CHECK(sdhci_data(&dev, 17, 0, t[i].flags, in, t[i].blocks) == KW_EINVAL);
    CHECK(hw.nlog == n);
    cfg.bus_width = 4;
    CHECK(kw_mmc_set_ios(&dev, &wide) == KW_EINVAL && dwcmshc_model_sd_hz(&hw) == 50000000u);
    CLEAN();
}

/* The handler when nobody waits. */
static void test_stray_interrupt(void)
{
    attached();
    CHECK(kw_drv_dwcmshc.isr(&dev) == 0);
    kw_reg_write16(BASE + SDH_EIE, 0x0001u);
    kw_reg_write16(BASE + 0x52u, 0x0001u);      /* Force Event */
    CHECK(kw_reg_read16(BASE + SDH_EIS) == 1u);
    CHECK(kw_drv_dwcmshc.isr(&dev) == 1 && kw_reg_read16(BASE + SDH_EIS) == 0u && kw_drv_dwcmshc.isr(&dev) == 0);
    CLEAN();
}

/* ---- S12: every size, at an odd address ---- */
static void test_polled_data(void)
{
    static const uint16_t blocks[] = { 1, 2, 64, 256 };
    static const uint8_t width[] = { 1, 4, 8 };
    uint32_t i, k;

    for (k = 0; k < 3u; k++) {
        up('A', NULL);
        CHECK(sdhci_walk(&dev, 52000000, width[k], KW_MMC_TIMING_HS) == KW_OK);
        CHECK((dwcmshc_model_get(&hw, SDH_HC1, 1) & 0x26u) == (width[k] == 8u ? 0x24u : width[k] == 4u ? 0x06u : 0x04u));
        CHECK((dwcmshc_model_get(&hw, SDH_HC2, 2) & 7u) == 1u);
        for (i = 0; i < 4u; i++) {
            memset(in, 0, sizeof in);
            sdhci_fill(out + 1, blocks[i], i + k);
            CHECK(sdhci_blocks(&dev, KW_MMC_DATA_WRITE, 100u * i, out + 1, blocks[i]) == KW_OK);
            CHECK(sdhci_same(out + 1, blocks[i], i + k));
            CHECK(sdhci_blocks(&dev, KW_MMC_DATA_READ, 100u * i, in + 3, blocks[i]) == KW_OK);
            CHECK(sdhci_same(in + 3, blocks[i], i + k));
            CHECK(in[2] == 0u && in[3u + blocks[i] * 512u] == 0u);
        }
        CLEAN();
    }
    CHECK(kw_stub_isr_count() == 0u && kw_drv_irq_missed == 0u);
}

#if MMC_TEST_ATTACHED
/* ---- with the protocol of subsys/emmc ------------------------------------------------------------------------ */
static void ready(void)
{
    sdhci_world('A', NULL);
    kw_stub_reset();
    d = HOST->data;
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(HOST));
}

/* S1 and S3. */
static void test_attached(void)
{
    struct kw_emmc_info info;

    ready();
    CHECK(hw.log[0].xfer == 0u && hw.log[0].nie == 0x0033u && hw.log[0].eie == 0x027Fu && hw.log[0].sd_hz <= 400000u);
    CHECK(kw_emmc_get_info(HOST, &info) == KW_OK && info.bus_width == 8u && info.timing == KW_MMC_TIMING_HS);
    CHECK(info.clock_hz == 50000000u && dwcmshc_model_sd_hz(&hw) == 50000000u);
    CHECK((info.cid[0] ^ emmc_card_cid(&card)[0]) >> 8 == 0u && (info.cid[0] & 0xFFu) == 0u);
    CHECK(memcmp(&info.cid[1], emmc_card_cid(&card) + 1, 12) == 0);
    CHECK(sdhci_violations() == 0u);
}

/* S8: slower than the data time-out of the controller. */
static void test_attached_slow_write(void)
{
    uint64_t t;

    ready();
    sdhci_fill(out, 1, 3);
    card.fault.busy_us = 3000000;
    t = kw_sim_time_us();
    CHECK(kw_emmc_write(HOST, KW_EMMC_AREA_USER, 5, out, 1) == KW_OK && kw_sim_time_us() - t >= 3000000u);
    CHECK(card.commands[24] + card.commands[25] == 1u);
    card.fault.busy_us = 300;
    CHECK(kw_emmc_read(HOST, KW_EMMC_AREA_USER, 5, in, 1) == KW_OK && sdhci_same(in, 1, 3));
    CHECK(sdhci_violations() == 0u);
}

/* S11: the line is masked. */
static void test_attached_no_interrupt(void)
{
    uint64_t t;

    ready();
    kw_arch_irq_disable(6);
    t = kw_sim_time_us();
    CHECK(kw_emmc_read(HOST, KW_EMMC_AREA_USER, 0, in, 4) == KW_ETIMEOUT && kw_sim_time_us() - t >= 1400000u);
    CHECK(idle() && kw_sim_violations == 0u);
}

/* S13: large and odd buffers, whatever the way. */
static void test_attached_data(void)
{
    ready();
    sdhci_fill(out + 1, 256, 4);
    CHECK(kw_emmc_write(HOST, KW_EMMC_AREA_USER, 1000, out + 1, 256) == KW_OK);
    CHECK(kw_emmc_read(HOST, KW_EMMC_AREA_USER, 1000, in, 256) == KW_OK && sdhci_same(in, 256, 4));
    CHECK(sdhci_violations() == 0u);
}

/* S14 */
static void test_attached_power(void)
{
    ready();
    sdhci_fill(out, 2, 5);
    CHECK(kw_emmc_write(HOST, KW_EMMC_AREA_USER, 7, out, 2) == KW_OK);
    CHECK(kw_pm_suspend() == KW_OK && sdhci_clocks() == 0u && dwcmshc_model_sd_hz(&hw) == 0u);
    CHECK(kw_emmc_read(HOST, KW_EMMC_AREA_USER, 7, in, 2) == KW_ENODEV);
    CHECK(kw_pm_resume() == 0 && sdhci_clocks() == 3u);
    CHECK(kw_emmc_read(HOST, KW_EMMC_AREA_USER, 7, in, 2) == KW_OK && sdhci_same(in, 2, 5));
    CHECK(sdhci_violations() == 0u);
}

/* S15 */
static void test_attached_contexts(void)
{
    uint32_t key, n;
    int r, q;

    ready();
    n = hw.nlog;
    key = kw_irq_lock();
    r = kw_emmc_read(HOST, KW_EMMC_AREA_USER, 0, in, 1);
    q = kw_emmc_quiesce(HOST);
    kw_irq_unlock(key);
    CHECK(r == KW_EISR && q == KW_EISR && hw.nlog == n && d->host.card.state == KW_EMMC_ST_READY);
    CHECK(kw_emmc_read(HOST, KW_EMMC_AREA_USER, 0, in, 1) == KW_OK && sdhci_violations() == 0u);
}
#endif

KW_TESTS_BEGIN
    KW_TEST(test_bring_up)
    KW_TEST(test_no_controller)
    KW_TEST(test_command_words)
    KW_TEST(test_level_after_error)
    KW_TEST(test_long_response)
    KW_TEST(test_divider)
    KW_TEST(test_clock_of_the_chip)
    KW_TEST(test_vendor_area)
    KW_TEST(test_card_detect)
    KW_TEST(test_inhibit)
    KW_TEST(test_errors)
    KW_TEST(test_arguments)
    KW_TEST(test_stray_interrupt)
    KW_TEST(test_polled_data)
#if MMC_TEST_ATTACHED
    KW_TEST(test_attached)
    KW_TEST(test_attached_slow_write)
    KW_TEST(test_attached_no_interrupt)
    KW_TEST(test_attached_data)
    KW_TEST(test_attached_power)
    KW_TEST(test_attached_contexts)
#endif
KW_TESTS_END

int main(void)
{
    unsigned i;

    for (i = 0; i < kw_ntests; i++) {
        kw_tests[i].fn();
        kw_sim_watch(NULL, NULL);
        if (sdhci_violations() != 0u)
            printf("%s: %s / %s\n", kw_tests[i].name, kw_sim_last_violation(), card.what != NULL ? card.what : "");
    }
    printf("1 cores, %d checks, %d failures\n", kw_test_checks, kw_test_failures);
    return kw_test_failures != 0;
}

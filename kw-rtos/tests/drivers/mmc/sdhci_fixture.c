/* See sdhci_fixture.h.
 * sdhci_fixture.h 참조 */
#include <string.h>
#include "clock/clk_reg.h"
#include "sdhci_fixture.h"

struct emmc_card card;
struct dwcmshc_model hw;
struct clk_reg_model clk;
struct kw_mmc_req last;
uint16_t sdhci_limit_ms;
static uint8_t pool[64u * EMMC_CHUNK_BYTES];

static uint32_t core_hz(void *arg) { return OSC_HZ / ((clk_reg_model_get(arg, 0x04) & 0x3FFu) + 1u); }
static int clocked(void *arg) { return (clk_reg_model_get(arg, 0x10) & 3u) == 3u; }
uint32_t sdhci_clocks(void) { return clk_reg_model_get(&clk, 0x10) & 3u; }

void sdhci_world(char part, void (*adjust)(struct kw_sim_model_cfg *cfg))
{
    static struct kw_sim_region r[2];
    static const struct kw_sim_model_cfg none;
    struct kw_sim_model_cfg cfg = { .irq = { 6 }, .link = { &card } };

    sdhci_limit_ms = 0;
    memset(kw_dev_clk0.state, 0, sizeof *kw_dev_clk0.state);
    memset(kw_dev_clk0.data, 0, sizeof(struct clk_reg_data));
    memset(HOST->state, 0, sizeof *HOST->state);
    memset(HOST->data, 0, sizeof(struct dwcmshc_data));
    kw_sim_bus_reset();
    emmc_card_fixture(&card, part, pool, 64);
    card.env = &kw_sim_host_env;
    clk_reg_model_init(&clk, &kw_sim_host_env, &none);
    dwcmshc_model_defaults(&cfg);
    if (adjust != NULL)
        adjust(&cfg);
    dwcmshc_model_init(&hw, &kw_sim_host_env, &cfg);
    hw.core_hz = core_hz;
    hw.clocked = clocked;
    hw.clock_arg = &clk;
    r[0] = (struct kw_sim_region){ KW_DT_CLK0_REG_BASE, 0x100u, &clk_reg_model_ops, &clk, "clk0" };
    r[1] = (struct kw_sim_region){ BASE, DWCMSHC_MODEL_SIZE, &dwcmshc_model_ops, &hw, "emmc0" };
    if (kw_sim_bus_map(&r[0]) != KW_OK || kw_sim_bus_map(&r[1]) != KW_OK)
        kw_sim_violation("sdhci_fixture: cannot map the models", BASE, 0);
}

/* The device reports its own to the bus, too.
 * 장치도 자체 위반을 버스에 보고한다. */
uint32_t sdhci_violations(void) { return kw_sim_violations + emmc_card_violations(&card); }

int sdhci_data(const struct kw_device *dev, uint8_t opcode, uint32_t arg, uint32_t flags, void *buf, uint32_t blocks)
{
    memset(&last, 0xA5, sizeof last);
    last.arg = arg;
    last.buf = buf;
    last.blocks = (uint16_t)blocks;
    last.timeout_ms = sdhci_limit_ms != 0u ? sdhci_limit_ms : (uint16_t)(3000u + 200u * blocks);
    last.opcode = opcode;
    last.flags = (uint8_t)flags;
    last.reserved = 0;
    return door_request(dev, &last);
}

int sdhci_cmd(const struct kw_device *dev, uint8_t opcode, uint32_t arg, uint32_t flags)
{
    return sdhci_data(dev, opcode, arg, flags, NULL, 0);
}

void sdhci_settle(const struct kw_device *dev)
{
    uint32_t n;

    for (n = 0; n < 100000u && door_busy(dev); n++)
        kw_drv_udelay(100u);
}

int sdhci_ios(const struct kw_device *dev, uint32_t hz, uint8_t width, uint8_t timing)
{
    const struct kw_mmc_ios ios = { .clock_hz = hz, .bus_width = width, .timing = timing, .power = KW_MMC_POWER_ON };

    kw_drv_udelay(100u);                /* 8 clocks behind the last transaction / 마지막 트랜잭션 뒤 클록 8회 */
    return door_set_ios(dev, &ios);
}

int sdhci_blocks(const struct kw_device *dev, uint32_t dir, uint32_t block, void *buf, uint32_t blocks)
{
    int read = dir == KW_MMC_DATA_READ, r;

    if (blocks == 1u) {
        r = sdhci_data(dev, read ? 17 : 24, block, R1 | dir, buf, 1);
    } else {
        r = sdhci_cmd(dev, 23, blocks, R1);
        if (r == KW_OK)
            r = sdhci_data(dev, read ? 18 : 25, block, R1 | dir, buf, blocks);
    }
    if (r == KW_OK)
        sdhci_settle(dev);
    return r;
}

/* CMD6: one byte of EXT_CSD.
 * CMD6은 EXT_CSD의 한 바이트를 바꾼다. */
static int byte(const struct kw_device *dev, uint32_t index, uint32_t value)
{
    int r = sdhci_cmd(dev, 6, 0x03000000u | index << 16 | value << 8, KW_MMC_RSP_R1B);

    sdhci_settle(dev);
    return r;
}

int sdhci_walk(const struct kw_device *dev, uint32_t hz, uint8_t width, uint8_t timing)
{
    uint32_t n = 0;
    int r = sdhci_ios(dev, 400000, 1, KW_MMC_TIMING_LEGACY);

    kw_drv_udelay(1000u);
    if (r == KW_OK)
        r = sdhci_cmd(dev, 0, 0, KW_MMC_RSP_NONE | KW_MMC_F_INIT);
    do {
        if (r == KW_OK)
            r = sdhci_cmd(dev, 1, 0x40FF8080u, KW_MMC_RSP_R3);
    } while (r == KW_OK && (last.resp[0] & 0x80000000u) == 0u && ++n < 100u);
    if (r == KW_OK)
        r = sdhci_cmd(dev, 2, 0, KW_MMC_RSP_R2);
    if (r == KW_OK)
        r = sdhci_cmd(dev, 3, RCA, R1);
    if (r == KW_OK)
        r = sdhci_ios(dev, 20000000, 1, KW_MMC_TIMING_LEGACY);
    if (r == KW_OK)
        r = sdhci_cmd(dev, 7, RCA, R1);
    if (r == KW_OK && timing == KW_MMC_TIMING_HS) {
        r = byte(dev, 185, 1);
        if (r == KW_OK)
            r = sdhci_ios(dev, hz, 1, timing);
    }
    if (r == KW_OK && width != 1u)
        r = byte(dev, 183, width == 8u ? 2 : 1);
    if (r == KW_OK)
        r = sdhci_ios(dev, hz, width, timing);
    return r == KW_OK ? sdhci_cmd(dev, 13, RCA, R1) : r;
}

void sdhci_card_recover(const struct kw_device *dev)
{
    if (sdhci_cmd(dev, 13, RCA, R1) == KW_OK && ((last.resp[0] >> 9 & 15u) == EMMC_DATA || (last.resp[0] >> 9 & 15u) == EMMC_RCV))
        (void)sdhci_cmd(dev, 12, 0, KW_MMC_RSP_R1B);
    sdhci_settle(dev);
    (void)sdhci_cmd(dev, 13, RCA, R1);
}

static uint8_t content(uint32_t at, uint32_t seed) { return (uint8_t)(seed * 37u + at + (at >> 9) * 11u + (at >> 2)); }

void sdhci_fill(uint8_t *buf, uint32_t blocks, uint32_t seed)
{
    uint32_t i;

    for (i = 0; i < blocks * 512u; i++)
        buf[i] = content(i, seed);
}

int sdhci_same(const uint8_t *buf, uint32_t blocks, uint32_t seed)
{
    uint32_t i;

    for (i = 0; i < blocks * 512u; i++)
        if (buf[i] != content(i, seed))
            return 0;
    return 1;
}

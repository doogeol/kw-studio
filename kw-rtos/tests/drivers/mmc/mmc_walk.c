/* See mmc_walk.h.
 * mmc_walk.h 참조 */
#include <string.h>
#include "mmc_walk.h"

struct kw_mmc_req walk_req;

int walk_cmd(const struct kw_device *dev, uint32_t opcode, uint32_t arg, uint32_t flags)
{
    walk_req = (struct kw_mmc_req){ .arg = arg, .opcode = (uint8_t)opcode, .flags = (uint8_t)flags };
    return door_request(dev, &walk_req);
}

int walk_data(const struct kw_device *dev, uint32_t opcode, uint32_t arg, uint32_t dir, void *buf, uint32_t n, uint32_t ms)
{
    walk_req = (struct kw_mmc_req){ .arg = arg, .buf = buf, .blocks = (uint16_t)n, .timeout_ms = (uint16_t)ms,
                                    .opcode = (uint8_t)opcode, .flags = (uint8_t)(KW_MMC_RSP_R1 | dir) };
    return door_request(dev, &walk_req);
}

int walk_ios(const struct kw_device *dev, uint32_t hz, uint32_t width, uint32_t timing)
{
    const struct kw_mmc_ios ios = { .clock_hz = hz, .bus_width = (uint8_t)width, .timing = (uint8_t)timing, .power = KW_MMC_POWER_ON };

    kw_drv_udelay(100u);                                /* 8 clocks behind the last transaction / 마지막 트랜잭션 뒤 클록 8회 */
    return door_set_ios(dev, &ios);
}

int walk_busy(const struct kw_device *dev)
{
    uint32_t i;

    for (i = 0; i < 10000u; i++) {
        if (!door_busy(dev))
            return KW_OK;
        kw_drv_udelay(100u);
    }
    return KW_ETIMEOUT;
}

static int write_byte(const struct kw_device *dev, uint32_t index, uint32_t value)
{
    int r = walk_cmd(dev, 6, 3u << 24 | index << 16 | value << 8, KW_MMC_RSP_R1B);

    return r != KW_OK ? r : walk_busy(dev);
}

int walk_up(const struct kw_device *dev, uint32_t hz, uint32_t width, int *sector)
{
    const uint32_t timing = hz > 26000000u ? KW_MMC_TIMING_HS : KW_MMC_TIMING_LEGACY;
    uint32_t i;
    int r = walk_ios(dev, 400000, 1, KW_MMC_TIMING_LEGACY);

    kw_drv_udelay(1000u);
    if (r == KW_OK)
        r = walk_cmd(dev, 0, 0, KW_MMC_RSP_NONE | KW_MMC_F_INIT);
    if (r != KW_OK)
        return r;
    for (i = 0; i < 1000u; i++) {
        r = walk_cmd(dev, 1, 0x40FF8080u, KW_MMC_RSP_R3);
        if (r != KW_OK)
            return walk_req.err == KW_MMC_ERR_RSP_TIMEOUT ? KW_ENODEV : r;
        if (walk_req.resp[0] >> 31 != 0u)
            break;
        kw_drv_udelay(1000u);
    }
    *sector = (walk_req.resp[0] >> 30 & 1u) != 0u;
    r = walk_cmd(dev, 2, 0, KW_MMC_RSP_R2);
    if (r == KW_OK)
        r = walk_cmd(dev, 3, WALK_RCA, KW_MMC_RSP_R1);
    if (r == KW_OK)
        r = walk_cmd(dev, 7, WALK_RCA, KW_MMC_RSP_R1);
    if (r == KW_OK)
        r = walk_busy(dev);
    if (r == KW_OK && timing == KW_MMC_TIMING_HS)
        r = write_byte(dev, 185, 1);
    if (r == KW_OK)
        r = walk_ios(dev, hz, 1, timing);
    if (r == KW_OK && width != 1u)
        r = write_byte(dev, 183, width == 8u ? 2 : 1);
    return r != KW_OK ? r : walk_ios(dev, hz, width, timing);
}

int walk_settle(const struct kw_device *dev)
{
    int r = walk_cmd(dev, 13, WALK_RCA, KW_MMC_RSP_R1);
    uint32_t state = walk_req.resp[0] >> 9 & 15u;

    if (r == KW_OK && (state == 5u || state == 6u))
        r = walk_cmd(dev, 12, 0, KW_MMC_RSP_R1B);
    return r != KW_OK ? r : walk_busy(dev);
}

int walk_rw(const struct kw_device *dev, int sector, uint32_t block, void *buf, uint32_t n, uint32_t dir)
{
    int r = n > 1u ? walk_cmd(dev, 23, n, KW_MMC_RSP_R1) : KW_OK;

    if (r == KW_OK)
        r = walk_data(dev, (dir == KW_MMC_DATA_READ ? 17u : 24u) + (n > 1u), sector ? block : 512u * block, dir, buf, n, 5000);
    return r != KW_OK ? r : walk_busy(dev);
}

/* eMMC subsystem: the calls of its users. Each asks for the arguments and the state of the device, takes the lock of the host,
 * asks again under it, works and returns.
 * eMMC 하위 시스템의 사용자 호출이다. 각 호출은 인자와 장치 상태를 확인하고 호스트 잠금을 잡아 다시 확인한 뒤 작업하고
 * 반환한다. */
#include <stddef.h>
#include <string.h>
#include <kw/kw_export.h>
#include "kw_emmc_priv.h"

KW_EXPORT_HEADER(mmc, "kw/emmc.h");
KW_EXPORT_RULE(mmc, "const " KW_EXPORT_CODES
               " KW_EMMC_AREA_USER KW_EMMC_AREA_BOOT1 KW_EMMC_AREA_BOOT2 KW_EMMC_ERASE_TRIM KW_EMMC_ERASE_DISCARD "
               "KW_EMMC_ST_NONE KW_EMMC_ST_READY KW_EMMC_ST_STALE KW_EMMC_ST_QUIET KW_EMMC_ST_FAILED KW_EMMC_F_SECTOR "
               "KW_EMMC_F_CACHE KW_EMMC_F_TRIM KW_EMMC_F_DISCARD KW_EMMC_F_RST_N KW_EMMC_F_NOTIFY KW_EMMC_F_REL_WR "
               "KW_EMMC_F_DIRTY");

int kw_emmc_may(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count, uint32_t op)
{
    if (op == EMMC_OP_READ)
        return KW_OK;
    return KW_GUARD_CHECK(LATCH, !kw_guard_latched()) ? kw_guard_write(dev, area, block, count) : KW_EGUARD;
}

int kw_emmc_begin(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf, uint32_t count, uint32_t op)
{
    uint32_t bytes = 0;
    int r;

    if (op != EMMC_OP_READ && !KW_GUARD_CHECK(LATCH, !kw_guard_latched()))
        return KW_EGUARD;
    if (!KW_GUARD_CHECK(EMMC_BUF, (op == EMMC_OP_ERASE || kw_span_mul(count, KW_MMC_BLOCK, &bytes)) && kw_span_mem(buf, bytes)) ||
        (op == EMMC_OP_READ && !KW_GUARD_CHECK(MEM_M1, kw_guard_dest(buf, bytes))) || area > KW_EMMC_AREA_BOOT2)
        return KW_EINVAL;
    if (!kw_dev_is_ready(dev))                          /* before the lock: a host that was never probed has none
                                                         * 잠금 전에 확인한다. 탐색하지 않은 호스트에는 잠금이 없다. */
        return KW_ENODEV;
    r = kw_mmc_host_lock(dev);
    if (r != KW_OK)
        return r;
    r = kw_emmc_enter(dev, area, block, count);
    if (r == KW_OK)
        r = kw_emmc_may(dev, area, block, count, op);
    if (r != KW_OK)
        kw_mmc_host_unlock(dev);
    return r;
}

int kw_emmc_read(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t count)
{
    KW_DEVICE_REQUIRE(MMC, dev);
    int r = kw_emmc_begin(dev, area, block, buf, count, EMMC_OP_READ);

    if (r != KW_OK)
        return r;
    if (count != 0u)
        r = kw_emmc_transfer(dev, area, block, buf, count, EMMC_OP_READ);
    kw_mmc_host_unlock(dev);
    return r;
}
KW_EXPORT(mmc, kw_emmc_read);

int kw_emmc_write(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf, uint32_t count)
{
    KW_DEVICE_REQUIRE(MMC, dev);
    uint32_t op = EMMC_OP_WRITE;
    int r = kw_emmc_begin(dev, area, block, buf, count, op);

    if (r != KW_OK)
        return r;
    if (KW_CFG_EMMC_RELIABLE && count == 1u && (emmc_card(dev)->flags & KW_EMMC_F_REL_WR))
        op = EMMC_OP_WRITE_REL;                         /* the state blocks of the updater and of a file system come this way
                                                         * 업데이트 코드와 파일 시스템의 상태 블록이 이 경로로 온다 */
    if (count != 0u)
        r = kw_emmc_transfer(dev, area, block, (void *)(uintptr_t)buf, count, op);
    kw_mmc_host_unlock(dev);
    return r;
}
KW_EXPORT(mmc, kw_emmc_write);

#if KW_CFG_EMMC_RELIABLE
int kw_emmc_write_reliable(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf, uint32_t count)
{
    KW_DEVICE_REQUIRE(MMC, dev);
    int r = kw_emmc_begin(dev, area, block, buf, count, EMMC_OP_WRITE_REL);

    if (r != KW_OK)
        return r;
    if (!(emmc_card(dev)->flags & KW_EMMC_F_REL_WR))
        r = KW_ENOTSUP;
    else if (count != 0u)
        r = kw_emmc_transfer(dev, area, block, (void *)(uintptr_t)buf, count, EMMC_OP_WRITE_REL);
    kw_mmc_host_unlock(dev);
    return r;
}
KW_EXPORT(mmc, kw_emmc_write_reliable);
#endif

int kw_emmc_sync(const struct kw_device *dev)
{
    KW_DEVICE_REQUIRE(MMC, dev);
    int r = kw_emmc_begin(dev, KW_EMMC_AREA_USER, 0, dev, 0, EMMC_OP_READ);

    if (r != KW_OK)
        return r;
    r = kw_emmc_flush(dev);
    kw_mmc_host_unlock(dev);
    return r;
}
KW_EXPORT(mmc, kw_emmc_sync);

int kw_emmc_get_info(const struct kw_device *dev, struct kw_emmc_info *info)
{
    KW_DEVICE_REQUIRE(MMC, dev);
    const struct kw_mmc_host *h = dev->data;
    const struct kw_emmc_card *c = &h->card;
    int r = kw_emmc_begin(dev, KW_EMMC_AREA_USER, 0, info, 0, EMMC_OP_READ);

    if (r != KW_OK)
        return r;
    memcpy(info->cid, c->cid, sizeof info->cid);
    info->sec_count = c->sec_count;
    info->boot_blocks = c->boot_blocks;
    info->clock_hz = h->actual_hz;
    info->ext_csd_rev = c->rev;
    info->bus_width = c->width;
    info->timing = c->timing;
    info->flags = c->flags;
    info->size_doubt = c->size_doubt;
    memset(info->reserved, 0, sizeof info->reserved);
    kw_mmc_host_unlock(dev);
    return KW_OK;
}
KW_EXPORT(mmc, kw_emmc_get_info);

int kw_emmc_get_ext_csd(const struct kw_device *dev, void *buf)
{
    KW_DEVICE_REQUIRE(MMC, dev);
    uint32_t left = KW_CFG_EMMC_RETRIES;
    /* As if it were block 0: a block long is what goes to buf.
     * 블록 0과 마찬가지로 buf에 블록 하나 분량을 넣는다. */
    int r = kw_emmc_begin(dev, KW_EMMC_AREA_USER, 0, buf, 1, EMMC_OP_READ);

    if (r != KW_OK)
        return r;
    for (;;) {
        r = kw_emmc_read_ext_csd(dev, buf);
        if (r == KW_OK)
            r = kw_emmc_check(dev);
        if (r == KW_OK || !kw_emmc_again(dev, &left))
            break;
    }
    kw_mmc_host_unlock(dev);
    return r;
}
KW_EXPORT(mmc, kw_emmc_get_ext_csd);

int kw_emmc_get_status(const struct kw_device *dev, uint32_t *status)
{
    KW_DEVICE_REQUIRE(MMC, dev);
    uint32_t left = KW_CFG_EMMC_RETRIES;
    int r = kw_emmc_begin(dev, KW_EMMC_AREA_USER, 0, status, 0, EMMC_OP_READ);

    if (r != KW_OK)
        return r;
    do {
        r = kw_emmc_cmd(dev, EMMC_SEND_STATUS, EMMC_RCA_ARG, KW_MMC_RSP_R1, status);
    } while (r != KW_OK && kw_emmc_again(dev, &left));
    kw_mmc_host_unlock(dev);
    return r;
}
KW_EXPORT(mmc, kw_emmc_get_status);

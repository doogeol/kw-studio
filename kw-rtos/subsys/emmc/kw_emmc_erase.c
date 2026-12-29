/* eMMC subsystem: trim and discard, option KW_CFG_EMMC_ERASE.
 * eMMC 하위 시스템의 trim과 discard다. KW_CFG_EMMC_ERASE 옵션으로 켠다. */
#include <kw/kw_export.h>
#include "kw_emmc_priv.h"

#if KW_CFG_EMMC_ERASE

static int emmc_erase_cmd(const struct kw_device *dev, uint32_t opcode, uint32_t arg)
{
    uint32_t st;
    int r = kw_emmc_cmd(dev, opcode, arg, opcode == EMMC_ERASE ? KW_MMC_RSP_R1B : KW_MMC_RSP_R1, &st);

    return r == KW_OK ? kw_emmc_status_error(st) : r;
}

/* One range, both ends included, as a sequence that nothing may come between: the lock of the host is held. It may touch two erase
 * groups, and the device states its time for one: hence twice the unit of 300 ms.
 * 양 끝을 포함한 범위 하나를 처리한다. 호스트 잠금을 잡아 중간에 다른 명령이 끼지 않도록 한다. 지우기 그룹 두 개에 걸칠 수
 * 있는데 장치가 알리는 시간은 한 그룹 기준이므로 300 ms 단위의 두 배를 쓴다. */
static int emmc_erase_piece(const struct kw_device *dev, uint32_t area, uint32_t first, uint32_t last, uint32_t mode)
{
    const struct kw_emmc_card *c = emmc_card(dev);
    const uint32_t n = last - first + 1u;               /* 0 or a huge number if the ends are the wrong way round
                                                         * 양 끝의 순서가 바뀌면 0 또는 매우 큰 값 */
    uint32_t from;
    int r = kw_emmc_issue(dev, area, first, n, EMMC_ERASE_BLOCKS, &from);

    if (r != KW_OK)
        return r;
    r = emmc_erase_cmd(dev, EMMC_ERASE_FIRST, from);
    if (r == KW_OK)
        r = emmc_erase_cmd(dev, EMMC_ERASE_LAST, from + ((n - 1u) << c->shift));
    if (r == KW_OK)
        r = emmc_erase_cmd(dev, EMMC_ERASE, mode);
    if (r == KW_OK)
        r = kw_emmc_wait_busy(dev, EMMC_ERASE_UNIT_MS * 2u * (c->trim_mult != 0u ? c->trim_mult : 1u));
    return kw_emmc_judged(r == KW_OK ? kw_emmc_check(dev) : r, first, n);
}

int kw_emmc_erase(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count, uint32_t mode)
{
    KW_DEVICE_REQUIRE(MMC, dev);
    int r;

    if (mode != KW_EMMC_ERASE_TRIM && mode != KW_EMMC_ERASE_DISCARD)
        return KW_EINVAL;
    r = kw_emmc_begin(dev, area, block, dev, count, EMMC_OP_ERASE);
    if (r != KW_OK)
        return r;
    if (!(emmc_card(dev)->flags & (mode == KW_EMMC_ERASE_TRIM ? KW_EMMC_F_TRIM : KW_EMMC_F_DISCARD)))
        r = KW_ENOTSUP;
    else if (count != 0u)
        r = kw_emmc_guard(dev, area, block, count);
    if (r == KW_OK && count != 0u && area != KW_EMMC_AREA_USER)
        r = kw_emmc_area_begin(dev, area);
    if (r == KW_OK && count != 0u) {
        do {
            uint32_t n = count < EMMC_ERASE_BLOCKS ? count : EMMC_ERASE_BLOCKS;

            r = emmc_erase_piece(dev, area, block, block + n - 1u, mode);
            block += n;
            count -= n;
            if (r == KW_OK && count != 0u)
                r = kw_emmc_may(dev, area, block, count, EMMC_OP_ERASE);
        } while (r == KW_OK && count != 0u);
        if (r != KW_OK)                 /* not repeated: the caller has lost nothing, the blocks hold no data for him
                                         * 재시도하지 않는다. 이 블록에는 호출자에게 필요한 데이터가 없어 잃은 것이 없다. */
            kw_emmc_settle(dev);
        if (area != KW_EMMC_AREA_USER)
            r = kw_emmc_area_end(dev, r);
    }
    kw_mmc_host_unlock(dev);
    return r;
}
KW_EXPORT(mmc, kw_emmc_erase);
#endif

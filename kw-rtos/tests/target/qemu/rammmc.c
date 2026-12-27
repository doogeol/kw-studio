/* Driver and device of rammmc.h, by the rules of doc/drivers/mmc.md for a host.
 * doc/drivers/mmc.md의 호스트 규칙에 따른 rammmc.h의 드라이버와 장치. */
#include <string.h>
#include <kw/dtcfg/rammmc.h>
#include "mmc/mmc_owner.h"
#include "rammmc.h"

/* What CMD8 answers: EXT_CSD of a 5.1 device without cache, high speed and wider bus.
 * CMD8은 캐시, 고속 모드, 더 넓은 버스를 지원하지 않는 5.1 장치의 EXT_CSD로 응답한다. */
static void ext_csd(uint8_t *e)
{
    memset(e, 0, KW_MMC_BLOCK);
    e[192] = 8u;
    e[196] = 1u;
    e[212 + 2] = (uint8_t)(RAMMMC_BLOCKS >> 16);
    e[226] = RAMMMC_BOOT / 256u;
}

static void data(struct rammmc_data *d, const struct kw_mmc_req *req)
{
    void (*inside)(void) = d->inside;
    uint32_t i;

    if (req->opcode == 8u) {
        ext_csd(req->buf);
        return;
    }
    if (req->opcode == 17u && inside != NULL) {
        d->inside = NULL;
        inside();
    }
    for (i = 0u; i < req->blocks; i++) {
        uint8_t *at = (uint8_t *)req->buf + i * KW_MMC_BLOCK, *own = req->arg + i < RAMMMC_HELD ? d->medium[req->arg + i] : NULL;

        if ((req->flags & KW_MMC_DATA_WRITE) != 0u && own != NULL)
            memcpy(own, at, KW_MMC_BLOCK);
        else if ((req->flags & KW_MMC_DATA_READ) != 0u && own != NULL)
            memcpy(at, own, KW_MMC_BLOCK);
        else if ((req->flags & KW_MMC_DATA_READ) != 0u)
            memset(at, 0, KW_MMC_BLOCK);
    }
}

static int rammmc_request(const struct kw_device *dev, struct kw_mmc_req *req)
{
    struct rammmc_data *d = dev->data;
    const uint32_t both = KW_MMC_DATA_READ | KW_MMC_DATA_WRITE;
    void (*entry)(void) = d->entry;
    int r;

    if ((req->flags & both) == both || ((req->flags & both) != 0u && (req->blocks == 0u || req->blocks > d->host.max_blocks)))
        return KW_EINVAL;
    if (entry != NULL) {
        d->entry = NULL;
        entry();
    }
    r = kw_mmc_pass(dev, req->opcode);
    if (r != KW_OK) {
        req->err = KW_MMC_ERR_HOST;
        req->resp[0] = 0u;
        return r;
    }
    d->seen++;
    d->last = req->opcode;
    req->err = 0u;
    req->resp[0] = req->opcode == 1u ? 0xC0FF8080u : 0x00000900u;       /* ready, sector addresses; transfer state, ready for data
         * 준비 완료, 섹터 주소 사용, 전송 상태, 데이터 수신 준비 완료 */
    if (req->opcode == 9u) {                            /* CSD: version 4, 26 MHz, blocks of 512 bytes, C_SIZE 0xFFF
                                                         * CSD는 버전 4, 26 MHz, 512바이트 블록, C_SIZE 0xFFF다 */
        req->resp[3] = 4u << 26 | 0x32u;
        req->resp[2] = 9u << 16 | 0x3FFu;
        req->resp[1] = 0xC0000000u;
        req->resp[0] = 0u;
    }
    if ((req->flags & both) != 0u)
        data(d, req);
    return KW_OK;
}

static int rammmc_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    struct rammmc_data *d = dev->data;
    int r = kw_mmc_pass(dev, KW_MMC_PASS_IOS);

    if (r != KW_OK)
        return r;
    d->seen++;
    d->host.actual_hz = ios->power == KW_MMC_POWER_ON ? ios->clock_hz : 0u;
    return KW_OK;
}

static int rammmc_card_busy(const struct kw_device *dev) { (void)dev; return 0; }

static int rammmc_probe(const struct kw_device *dev)
{
    struct rammmc_data *d = dev->data;
    int r = kw_mmc_life(dev, KW_MMC_LIFE_START);

    if (r != KW_OK)
        return r;
    kw_mmc_host_init(dev);
    d->host.f_max = 26000000u;
    d->host.max_blocks = 8u;
    d->door = kw_mmc_owner_request;
    d->lock = kw_mmc_host_lock;
    d->unlock = kw_mmc_host_unlock;
    return kw_emmc_attach(dev);
}

const struct kw_mmc_ops rammmc_api = { .request = rammmc_request, .set_ios = rammmc_set_ios, .card_busy = rammmc_card_busy };
const struct kw_driver kw_drv_rammmc = { .probe = rammmc_probe, .api = &rammmc_api };

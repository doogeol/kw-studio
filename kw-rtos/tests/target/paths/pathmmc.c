/* Driver of the host of pathmmc.h.
 * pathmmc.h 호스트의 드라이버. */
#include <string.h>
#include <kw/dtcfg/pathmmc.h>
#include "mmc/mmc_owner.h"
#include "pathmmc.h"

static int pathmmc_request(const struct kw_device *dev, struct kw_mmc_req *req)
{
    struct pathmmc_data *d = dev->data;
    int r = kw_mmc_pass(dev, req->opcode);

    if (r != KW_OK)
        return r;
    d->commands++;
    req->err = 0u;
    req->resp[0] = 0x00000900u;                         /* transfer state, ready for data
                                                         * 전송 상태로 데이터를 받을 준비가 됐다 */
    if (req->blocks != 0u && req->opcode != 8u) {
        d->moved += req->blocks;
    } else if (req->opcode == 8u) {                     /* EXT_CSD of a 5.1 device / 5.1 장치의 EXT_CSD */
        uint8_t *e = req->buf;

        memset(e, 0, KW_MMC_BLOCK);
        e[192] = 8u;
        e[214] = 0x80u;
    } else if (req->opcode == 1u) {
        req->resp[0] = 0xC0FF8080u;
    } else if (req->opcode == 9u) {                     /* CSD: version 4, 26 MHz, C_SIZE FFFh
                                                         * CSD는 버전 4, 26 MHz, C_SIZE FFFh다 */
        req->resp[3] = 4u << 26 | 0x32u;
        req->resp[2] = 9u << 16 | 0x3FFu;
        req->resp[1] = 0xC0000000u;
    }
    return KW_OK;
}

static int pathmmc_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    int r = kw_mmc_pass(dev, KW_MMC_PASS_IOS);

    if (r == KW_OK)
        ((struct pathmmc_data *)dev->data)->host.actual_hz = ios->clock_hz;
    return r;
}

static int pathmmc_card_busy(const struct kw_device *dev) { (void)dev; return 0; }

static int pathmmc_probe(const struct kw_device *dev)
{
    struct pathmmc_data *d = dev->data;
    int r = kw_mmc_life(dev, KW_MMC_LIFE_START);

    if (r != KW_OK)
        return r;
    kw_mmc_host_init(dev);
    d->host.f_max = 26000000u;
    d->host.max_blocks = 256u;
    return kw_emmc_attach(dev);
}

const struct kw_mmc_ops pathmmc_api = { .request = pathmmc_request, .set_ios = pathmmc_set_ios, .card_busy = pathmmc_card_busy };
const struct kw_driver kw_drv_pathmmc = { .probe = pathmmc_probe, .api = &pathmmc_api };

/* Driver and devices of ramspi.h, by the rules of doc/drivers.md for the class.
 * doc/drivers.md의 클래스 규칙에 따른 ramspi.h의 드라이버와 장치. */
#include <string.h>
#include <kw/dtcfg/ramspi.h>
#include <kw/reg.h>
#include "ramspi.h"

static void flash(struct ramspi_data *d, const struct kw_spi_mem_op *op)
{
    static const uint8_t id[3] = { 0xEF, 0x40, 0x16 };
    void (*inside)(void) = d->inside;
    uint8_t *to = op->data;
    uint32_t i;

    if (inside != NULL && op->len != 0u) {
        d->inside = NULL;
        inside();
    }
    if (op->opcode == 0x06u || op->opcode == 0x02u || op->opcode == 0x20u || op->opcode == 0xD8u || (op->flags & KW_SPI_MEM_OUT) != 0u) {
        d->changes++;
        return;
    }
    for (i = 0u; i < op->len; i++)
        to[i] = op->opcode == 0x9Fu ? id[i % 3u] : op->opcode == 0x03u || op->opcode == 0x0Bu ? ramspi_byte(op->addr + i) :
                op->opcode == 0x5Au ? 0xFFu : 0u;           /* no SFDP table; status registers of 0
                                                             * SFDP 표가 없고 상태 레지스터는 0이다 */
}

static int ramspi_transfer(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    (void)dev; (void)cfg; (void)bufs; (void)n;
    return KW_ENOTSUP;
}

static int ramspi_mem(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    const struct ramspi_cfg *x = dev->cfg;
    struct ramspi_data *d = dev->data;
    uint32_t cs;
    int r;

    if (cfg->cs >= x->num_cs || (op->flags & KW_SPI_MEM_LINES) != 0u)
        return KW_ENOTSUP;
    if ((op->flags & KW_SPI_MEM_CHECK) != 0u)
        return KW_OK;
    r = KW_SPI_HELD(RAMSPI_ANY_FLASH_CS, dev, x->flash_cs, cfg->cs);
    if (r != KW_OK)
        return r;
    if (kw_spi_cfg_is_new(&d->bus, cfg))
        d->ctrl = KW_FIELD_PREP(RAMSPI_CS, cfg->cs);
    cs = KW_FIELD_GET(RAMSPI_CS, d->ctrl);
    r = KW_SPI_ISSUE(RAMSPI_ANY_FLASH_CS, dev, x->flash_cs, cs);
    if (r != KW_OK)
        return r;
    d->selects[cs & 1u]++;
    if (cs == 0u)
        flash(d, op);
    else if ((op->flags & KW_SPI_MEM_OUT) == 0u && op->len != 0u)
        memset(op->data, 0x5A, op->len);
    return KW_OK;
}

static int ramspi_probe(const struct kw_device *dev)
{
    const struct ramspi_cfg *x = dev->cfg;
    int r = KW_SPI_LIFE(RAMSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_SPI_LIFE_START);

    if (r == KW_OK)
        kw_spi_bus_init(dev);
    return r;
}
static int ramspi_resume(const struct kw_device *dev)
{
    const struct ramspi_cfg *x = dev->cfg;

    return KW_SPI_LIFE(RAMSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_SPI_LIFE_START);
}
static int ramspi_suspend(const struct kw_device *dev)
{
    const struct ramspi_cfg *x = dev->cfg;
    int r = KW_SPI_LIFE(RAMSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_SPI_LIFE_STOP);

    if (r == KW_OK)
        r = kw_spi_bus_lock(dev);

    if (r == KW_OK)
        kw_spi_bus_unlock(dev);
    return r;
}
static void ramspi_remove(const struct kw_device *dev) { (void)ramspi_suspend(dev); }

const struct kw_spi_ops ramspi_api = { .transfer = ramspi_transfer, .mem = ramspi_mem };
const struct kw_driver kw_drv_ramspi = {
    .probe = ramspi_probe, .remove = ramspi_remove, .suspend = ramspi_suspend, .resume = ramspi_resume, .api = &ramspi_api,
};

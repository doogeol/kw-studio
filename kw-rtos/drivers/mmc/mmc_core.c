/* Class core "mmc": the lock of a host and its class part. The protocol is in subsys/emmc, which the line of the class in
 * dts/bindings/classes.json brings into every image that has an eMMC host. */
#include <stddef.h>
#include <string.h>
#include <kw/drivers/mmc.h>
#include <kw/kw.h>
#include <kw/kw_export.h>

#if !KW_CFG_EMMC
#error "a devicetree with an eMMC host needs KW_CFG_EMMC=1: set it in the options of the board, or disable the node"
#endif

void kw_mmc_host_init(const struct kw_device *dev)
{
    struct kw_mmc_host *h = dev->data;
#if KW_CFG_MMC_DMA
    const uint8_t stuck = h->stuck;
#endif

    /* The two locks survive the replacement of a loadable driver, and so does the mark of a controller that may still master
     * the bus; everything else starts anew. */
    (void)kw_drv_class_part(dev, sizeof(*h), &h->lock);
    memset((uint8_t *)h + offsetof(struct kw_mmc_host, wait), 0, sizeof(*h) - offsetof(struct kw_mmc_host, wait));
#if KW_CFG_MMC_DMA
    h->stuck = stuck;
#endif
}

#if KW_CFG_MMC_DMA
void kw_mmc_host_stuck(const struct kw_device *dev, int fenced, uint32_t flags)
{
    struct kw_mmc_host *h = dev->data;

    h->stuck = fenced != 0 ? KW_MMC_STUCK_FENCED : KW_MMC_STUCK_LOOSE;
    if (fenced == 0 && (flags & KW_MMC_DATA_READ) != 0u)
        kw_fatal_hook(7, NULL);
}
#endif

int kw_mmc_host_lock(const struct kw_device *dev)
{
    struct kw_mmc_host *h = dev->data;

    if (!kw_drv_can_block())
        return KW_EISR;             /* a command may take seconds: refused before anything is sent */
    return kw_drv_mutex_lock(&h->lock);
}

void kw_mmc_host_unlock(const struct kw_device *dev)
{
    struct kw_mmc_host *h = dev->data;

    kw_drv_mutex_unlock(&h->lock);
}

#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers the table and the class part, which a host driver compiles in. */
int kw_mmc_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(mmc_drv, "kw/drivers/mmc.h");
KW_EXPORT_RULE(mmc_drv, "const " KW_EXPORT_CODES
               " KW_MMC_BLOCK KW_MMC_RSP_PRESENT KW_MMC_RSP_136 KW_MMC_RSP_CRC KW_MMC_RSP_BUSY KW_MMC_RSP_OPCODE "
               "KW_MMC_RSP_NONE KW_MMC_RSP_R1 KW_MMC_RSP_R1B KW_MMC_RSP_R2 KW_MMC_RSP_R3 KW_MMC_DATA_READ "
               "KW_MMC_DATA_WRITE KW_MMC_F_INIT KW_MMC_ERR_RSP_TIMEOUT KW_MMC_ERR_RSP_CRC KW_MMC_ERR_RSP_BAD "
               "KW_MMC_ERR_DATA_TIMEOUT KW_MMC_ERR_DATA_CRC KW_MMC_ERR_DATA_END KW_MMC_ERR_FIFO KW_MMC_ERR_HOST "
               "KW_MMC_TIMING_LEGACY KW_MMC_TIMING_HS KW_MMC_POWER_OFF KW_MMC_POWER_ON KW_MMC_CAP_4BIT KW_MMC_CAP_8BIT "
               "KW_MMC_CAP_HS KW_MMC_CAP_HW_RESET KW_MMC_CAP_DMA KW_MMC_STUCK_FENCED KW_MMC_STUCK_LOOSE");
KW_EXPORT_ATTR(mmc_drv, kw_mmc_driver_register, kw_mmc_driver_register, "uses=kw_driver,kw_mmc_ops,kw_mmc_host");
KW_EXPORT(mmc_drv, kw_mmc_host_init);
#if KW_CFG_MMC_DMA
KW_EXPORT(mmc_drv, kw_mmc_host_stuck);
#endif
KW_EXPORT(mmc_drv, kw_mmc_host_lock);
KW_EXPORT(mmc_drv, kw_mmc_host_unlock);
#endif

/* Class core "mmc": the lock of a host and its class part. The protocol is in subsys/emmc, which the line of the class in
 * dts/bindings/classes.json brings into every image that has an eMMC host. */
#include <stddef.h>
#include <string.h>
#include <kw/drivers/mmc.h>
#include <kw/kw_export.h>

#if !KW_CFG_EMMC
#error "a devicetree with an eMMC host needs KW_CFG_EMMC=1: set it in the options of the board, or disable the node"
#endif

void kw_mmc_host_init(const struct kw_device *dev)
{
    struct kw_mmc_host *h = dev->data;

    /* The two locks survive the replacement of a loadable driver, everything else starts anew. */
    (void)kw_drv_class_part(dev, sizeof(*h), &h->lock);
    memset((uint8_t *)h + offsetof(struct kw_mmc_host, wait), 0, sizeof(*h) - offsetof(struct kw_mmc_host, wait));
}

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
KW_EXPORT_ATTR(mmc_drv, kw_mmc_driver_register, kw_mmc_driver_register, "uses=kw_driver,kw_mmc_ops,kw_mmc_host");
KW_EXPORT(mmc_drv, kw_mmc_host_init);
KW_EXPORT(mmc_drv, kw_mmc_host_lock);
KW_EXPORT(mmc_drv, kw_mmc_host_unlock);
#endif

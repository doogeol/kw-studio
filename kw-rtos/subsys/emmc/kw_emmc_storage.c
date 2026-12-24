/* eMMC subsystem: the calls of its users.
 * TEMPORARY stand-in: the protocol is not written yet, and no device is ever attached (kw_emmc.c). */
#include <kw/emmc.h>
#include <kw/kw_export.h>

KW_EXPORT_HEADER(mmc, "kw/emmc.h");

int kw_emmc_read(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t count)
{
    (void)dev; (void)area; (void)block; (void)buf; (void)count;
    return KW_ENODEV;
}
KW_EXPORT(mmc, kw_emmc_read);

int kw_emmc_write(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf, uint32_t count)
{
    (void)dev; (void)area; (void)block; (void)buf; (void)count;
    return KW_ENODEV;
}
KW_EXPORT(mmc, kw_emmc_write);

#if KW_CFG_EMMC_RELIABLE
int kw_emmc_write_reliable(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf, uint32_t count)
{
    (void)dev; (void)area; (void)block; (void)buf; (void)count;
    return KW_ENODEV;
}
KW_EXPORT(mmc, kw_emmc_write_reliable);
#endif

int kw_emmc_sync(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}
KW_EXPORT(mmc, kw_emmc_sync);

int kw_emmc_get_info(const struct kw_device *dev, struct kw_emmc_info *info)
{
    (void)dev; (void)info;
    return KW_ENODEV;
}
KW_EXPORT(mmc, kw_emmc_get_info);

int kw_emmc_get_ext_csd(const struct kw_device *dev, void *buf)
{
    (void)dev; (void)buf;
    return KW_ENODEV;
}
KW_EXPORT(mmc, kw_emmc_get_ext_csd);

int kw_emmc_get_status(const struct kw_device *dev, uint32_t *status)
{
    (void)dev; (void)status;
    return KW_ENODEV;
}
KW_EXPORT(mmc, kw_emmc_get_status);

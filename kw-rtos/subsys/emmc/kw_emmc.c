/* eMMC subsystem: set-up of the device behind a host, and its end.
 * TEMPORARY stand-in: the protocol is not written yet. Every host reports "no device", so a board with an eMMC links and
 * runs without it. */
#include <kw/emmc.h>
#include <kw/kw_export.h>

int kw_emmc_attach(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}
#if KW_CFG_DRIVER_MODULES
KW_EXPORT_HEADER(mmc_drv, "kw/drivers/mmc.h");
KW_EXPORT(mmc_drv, kw_emmc_attach);
#endif

int kw_emmc_detach(const struct kw_device *dev, int park)
{
    (void)dev; (void)park;
    return KW_OK;
}
#if KW_CFG_DRIVER_MODULES
KW_EXPORT(mmc_drv, kw_emmc_detach);
#endif

/* The next two are not exported: a reset of the board is the business of the firmware. */
int kw_emmc_quiesce(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

int kw_emmc_restart(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

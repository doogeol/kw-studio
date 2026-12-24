/* Class core "clock". The class has no state of its own: a call is one jump into the driver of the controller. */
#include <kw/drivers/clock.h>
#include <kw/kw_export.h>

#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers struct kw_clock_ops. */
int kw_clock_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(clock_drv, "kw/drivers/clock.h");
KW_EXPORT_RULE(clock_drv, "const " KW_EXPORT_CODES);
KW_EXPORT_ATTR(clock_drv, kw_clock_driver_register, kw_clock_driver_register, "uses=kw_driver,kw_clock_ops");
/* For drivers only: an enable count has no owner that the unload of a program could ask, while the remove() of a driver
 * always runs and gives its enables back. */
KW_EXPORT_THIN(clock_drv, kw_clkdev_enable);
KW_EXPORT_THIN(clock_drv, kw_clkdev_disable);
KW_EXPORT_THIN(clock_drv, kw_clkdev_set_rate);
#endif

#if KW_CFG_MODULES
KW_EXPORT_HEADER(clock, "kw/drivers/clock.h");
KW_EXPORT_RULE(clock, "const " KW_EXPORT_CODES);
KW_EXPORT_THIN(clock, kw_clkdev_get_rate);
#endif

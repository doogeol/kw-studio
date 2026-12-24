/* TEMPORARY stand-in for the core of class "timer": the class is not written yet. */
#include "kw/device.h"

#if KW_CFG_MODULES && KW_CFG_DRIVER_MODEL
/* What kw_dev_cb_purge() of the driver core calls: no device of the class works, so no callback of a module is there. */
int kw_hwtimer_cancel_alarm(const struct kw_device *dev);
int kw_hwtimer_cancel_alarm(const struct kw_device *dev) { (void)dev; return KW_ENODEV; }
#endif

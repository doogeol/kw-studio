/* TEMPORARY stand-in for the core of class "i2c": the class is not written yet. */
#include <kw/device.h>

#if KW_CFG_MODULES && KW_CFG_DRIVER_MODEL
/* What kw_dev_cb_purge() of the driver core calls: no device of the class works, so no callback of a module is there. */
uint32_t kw_i2c_target_purge(uintptr_t lo, uintptr_t hi);
uint32_t kw_i2c_target_purge(uintptr_t lo, uintptr_t hi) { (void)lo; (void)hi; return 0; }
#endif

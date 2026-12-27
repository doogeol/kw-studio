/* The driver of the tree as a module: this file and drivers/spmi/xspmi.c.
 * 트리의 드라이버를 모듈로 만든다. 이 파일과 drivers/spmi/xspmi.c를 쓴다. */
#include <kw/device.h>
#include <kw/drivers/spmi.h>
#include <kw/dtcfg/xspmi.h>
#include <kw/kw_module.h>

extern const struct kw_driver kw_drv_xspmi;

static int  start(void) { return kw_spmi_driver_register(&kw_drv_xspmi, KW_DT_COMPAT_XSPMI); }
static void stop(void)  { (void)kw_driver_unregister(&kw_drv_xspmi); }

KW_MODULE("xspmi", 1, start, stop);

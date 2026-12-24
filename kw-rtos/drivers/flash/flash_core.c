/* Class core "flash": the real copies of the class functions, for modules, and the registration of a loadable driver. */
#include <kw/drivers/flash.h>
#include <kw/kw_export.h>

_Static_assert(sizeof(struct kw_flash_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers struct kw_flash_ops. */
int kw_flash_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(flash_drv, "kw/drivers/flash.h");
KW_EXPORT_ATTR(flash_drv, kw_flash_driver_register, kw_flash_driver_register, "uses=kw_driver,kw_flash_ops");
#endif

#if KW_CFG_MODULES
KW_EXPORT_HEADER(flash, "kw/drivers/flash.h");
KW_EXPORT_THIN(flash, kw_flash_read);
KW_EXPORT_THIN(flash, kw_flash_geometry);
KW_EXPORT_THIN(flash, kw_flash_info);
KW_EXPORT_THIN(flash, kw_flash_write);
KW_EXPORT_THIN(flash, kw_flash_erase);
KW_EXPORT_THIN(flash, kw_flash_uid);

KW_EXPORT_HEADER(flash_prot, "kw/drivers/flash.h");
KW_EXPORT_THIN(flash_prot, kw_flash_protect);
KW_EXPORT_THIN(flash_prot, kw_flash_protection);
KW_EXPORT_THIN(flash_prot, kw_flash_sreg);
KW_EXPORT_THIN(flash_prot, kw_flash_seal);

KW_EXPORT_HEADER(flash_sec, "kw/drivers/flash.h");
KW_EXPORT_THIN(flash_sec, kw_flash_sec_read);
KW_EXPORT_THIN(flash_sec, kw_flash_sec_write);
KW_EXPORT_THIN(flash_sec, kw_flash_sec_erase);

KW_EXPORT_HEADER(flash_cmd, "kw/drivers/flash.h");
KW_EXPORT_THIN(flash_cmd, kw_flash_cmd);
#endif

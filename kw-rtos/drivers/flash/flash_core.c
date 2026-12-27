/* Class core "flash": the real copies of the class functions, for modules, and the registration of a loadable driver.
 * "flash" 클래스 코어는 모듈용 실제 클래스 함수와 동적 로드 드라이버 등록을 제공한다. */
#include <kw/drivers/flash.h>
#include <kw/kw_export.h>

_Static_assert(sizeof(struct kw_flash_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers struct kw_flash_ops.
 * 내보내기 키에 struct kw_flash_ops를 포함하도록 함수를 따로 둔다. */
int kw_flash_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(flash_drv, "kw/drivers/flash.h");
KW_EXPORT_RULE(flash_drv, "const " KW_EXPORT_CODES
               " KW_FLASH_CAP_ERASE_32K KW_FLASH_CAP_ERASE_64K KW_FLASH_CAP_ERASE_PAGE KW_FLASH_CAP_QUAD "
               "KW_FLASH_CAP_PROT KW_FLASH_CAP_PROT_VOLATILE KW_FLASH_CAP_UNITS KW_FLASH_CAP_UNITS_ONEWAY "
               "KW_FLASH_CAP_BOTTOM_ONEWAY KW_FLASH_CAP_FAIL_BITS KW_FLASH_CAP_SEC KW_FLASH_CAP_SEC_ERASE "
               "KW_FLASH_CAP_SEAL_POWER KW_FLASH_CAP_SEAL_PERM KW_FLASH_CAP_AMBIGUOUS KW_FLASH_CAP_UNKNOWN KW_FLASH_CAP_SIZE_DOUBT "
               "KW_FLASH_SCHEME_RANGE KW_FLASH_SCHEME_UNITS KW_FLASH_SR_OPEN KW_FLASH_SR_PIN KW_FLASH_SR_POWER "
               "KW_FLASH_SR_PERM KW_FLASH_PROT_VOLATILE KW_FLASH_PROT_STORED KW_FLASH_PROT_ADD KW_FLASH_PROT_REMOVE "
               "KW_FLASH_PROT_SCHEME_UNITS KW_FLASH_PROT_SCHEME_RANGE KW_FLASH_SEAL_SR_POWER KW_FLASH_SEAL_SR_PERM "
               "KW_FLASH_SEAL_UNITS KW_FLASH_SEAL_BOTTOM KW_FLASH_CMD_WREN KW_FLASH_SREG_VOLATILE");
KW_EXPORT_ATTR(flash_drv, kw_flash_driver_register, kw_flash_driver_register, "uses=kw_driver,kw_flash_ops");
#endif

#if KW_CFG_MODULES
KW_EXPORT_HEADER(flash, "kw/drivers/flash.h");
KW_EXPORT_RULE(flash, "const " KW_EXPORT_CODES
               " KW_FLASH_CAP_ERASE_32K KW_FLASH_CAP_ERASE_64K KW_FLASH_CAP_ERASE_PAGE KW_FLASH_CAP_QUAD "
               "KW_FLASH_CAP_PROT KW_FLASH_CAP_PROT_VOLATILE KW_FLASH_CAP_UNITS KW_FLASH_CAP_UNITS_ONEWAY "
               "KW_FLASH_CAP_BOTTOM_ONEWAY KW_FLASH_CAP_FAIL_BITS KW_FLASH_CAP_SEC KW_FLASH_CAP_SEC_ERASE "
               "KW_FLASH_CAP_SEAL_POWER KW_FLASH_CAP_SEAL_PERM KW_FLASH_CAP_AMBIGUOUS KW_FLASH_CAP_UNKNOWN KW_FLASH_CAP_SIZE_DOUBT");
KW_EXPORT_THIN(flash, kw_flash_read);
KW_EXPORT_THIN(flash, kw_flash_geometry);
KW_EXPORT_THIN(flash, kw_flash_info);
KW_EXPORT_THIN(flash, kw_flash_write);
KW_EXPORT_THIN(flash, kw_flash_erase);
KW_EXPORT_THIN(flash, kw_flash_uid);

KW_EXPORT_HEADER(flash_prot, "kw/drivers/flash.h");
KW_EXPORT_RULE(flash_prot, "const " KW_EXPORT_CODES
               " KW_FLASH_SCHEME_RANGE KW_FLASH_SCHEME_UNITS KW_FLASH_SR_OPEN KW_FLASH_SR_PIN KW_FLASH_SR_POWER "
               "KW_FLASH_SR_PERM KW_FLASH_PROT_VOLATILE KW_FLASH_PROT_STORED KW_FLASH_PROT_ADD KW_FLASH_PROT_REMOVE "
               "KW_FLASH_PROT_SCHEME_UNITS KW_FLASH_PROT_SCHEME_RANGE KW_FLASH_SEAL_SR_POWER KW_FLASH_SEAL_SR_PERM "
               "KW_FLASH_SEAL_UNITS KW_FLASH_SEAL_BOTTOM KW_FLASH_SREG_VOLATILE");
KW_EXPORT_THIN(flash_prot, kw_flash_protect);
KW_EXPORT_THIN(flash_prot, kw_flash_protection);
KW_EXPORT_THIN(flash_prot, kw_flash_sreg);
KW_EXPORT_THIN(flash_prot, kw_flash_seal);

KW_EXPORT_HEADER(flash_sec, "kw/drivers/flash.h");
KW_EXPORT_RULE(flash_sec, "const " KW_EXPORT_CODES);
KW_EXPORT_THIN(flash_sec, kw_flash_sec_read);
KW_EXPORT_THIN(flash_sec, kw_flash_sec_unlock);
KW_EXPORT_THIN(flash_sec, kw_flash_sec_write);
KW_EXPORT_THIN(flash_sec, kw_flash_sec_erase);

KW_EXPORT_HEADER(flash_cmd, "kw/drivers/flash.h");
KW_EXPORT_RULE(flash_cmd, "const " KW_EXPORT_CODES " KW_FLASH_CMD_WREN");
KW_EXPORT_THIN(flash_cmd, kw_flash_cmd);
#endif

/* Class core "block": the real copies of the class functions, for modules, and the registration of a loadable driver.
 * "block" 클래스 코어. 모듈용 클래스 함수의 실제 구현과 적재형 드라이버 등록을 담당한다. */
#include <kw/drivers/block.h>
#include <kw/kw_export.h>

_Static_assert(sizeof(struct kw_block_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers struct kw_block_ops.
 * 내보내기 키에 struct kw_block_ops를 포함하려고 별도 함수로 둔다. */
int kw_block_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(block_drv, "kw/drivers/block.h");
KW_EXPORT_RULE(block_drv, "const " KW_EXPORT_CODES);
KW_EXPORT_ATTR(block_drv, kw_block_driver_register, kw_block_driver_register, "uses=kw_driver,kw_block_ops");
#endif

#if KW_CFG_MODULES
KW_EXPORT_HEADER(block, "kw/drivers/block.h");
KW_EXPORT_RULE(block, "const " KW_EXPORT_CODES);
KW_EXPORT_THIN(block, kw_block_read);
KW_EXPORT_THIN(block, kw_block_write);
KW_EXPORT_THIN(block, kw_block_geometry);
KW_EXPORT_THIN(block, kw_block_sync);
#endif

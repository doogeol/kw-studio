/* Class core "clock". The class has no state of its own: a call is one jump into the driver of the controller.
 * "clock" 클래스 코어다. 자체 상태가 없어 컨트롤러 드라이버로 한 번 점프하면 된다. */
#include <kw/drivers/clock.h>
#include <kw/kw_export.h>

#if defined(KW_DT_CLASS_CLOCK) && KW_DT_CLASS_CLOCK > 0
extern inline __typeof__(kw_clk_enable) kw_clk_enable;
extern inline __typeof__(kw_clk_disable) kw_clk_disable;
extern inline __typeof__(kw_clk_get_rate) kw_clk_get_rate;
extern inline __typeof__(kw_clk_set_rate) kw_clk_set_rate;
#endif

#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers struct kw_clock_ops.
 * 내보내기 키에 struct kw_clock_ops를 포함하도록 함수를 따로 둔다. */
int kw_clock_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(clock_drv, "kw/drivers/clock.h");
KW_EXPORT_RULE(clock_drv, "const " KW_EXPORT_CODES);
KW_EXPORT_ATTR(clock_drv, kw_clock_driver_register, kw_clock_driver_register, "uses=kw_driver,kw_clock_ops");
/* For drivers only: an enable count has no owner that the unload of a program could ask, while the remove() of a driver
 * always runs and gives its enables back.
 * 드라이버 전용이다. 활성화 횟수에는 프로그램 언로드 때 확인할 소유자가 없지만 드라이버의 remove()는 항상 실행돼 활성화 요청을
 * 반납한다. */
KW_EXPORT_THIN(clock_drv, kw_clkdev_enable);
KW_EXPORT_THIN(clock_drv, kw_clkdev_disable);
KW_EXPORT_THIN(clock_drv, kw_clkdev_set_rate);
#endif

#if KW_CFG_MODULES
KW_EXPORT_HEADER(clock, "kw/drivers/clock.h");
KW_EXPORT_RULE(clock, "const " KW_EXPORT_CODES);
KW_EXPORT_THIN(clock, kw_clkdev_get_rate);
#endif

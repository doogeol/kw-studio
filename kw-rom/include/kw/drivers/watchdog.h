/**
 * @file
 * \~english @brief kw-rom: device class "watchdog".
 *           Its users name no device, because every wait loop calls it; a board without a watchdog has empty functions here.
 * \~korean  @brief kw-rom의 watchdog 장치 클래스다.
 *           모든 대기 루프가 호출하므로 사용자가 장치를 지정하지 않는다. watchdog이 없는 보드에서는 함수들이 아무 일도 하지
 *           않는다.
 */
#ifndef KW_DRIVERS_WATCHDOG_H
#define KW_DRIVERS_WATCHDOG_H
#include <kw/class.h>

struct kw_wdt_ops {
    void (*feed)(const struct kw_device *dev);          /**<
         * \~english @brief serves a running watchdog
         * \~korean  @brief 실행 중인 watchdog을 갱신한다.
         */
    int  (*arm)(const struct kw_device *dev, uint32_t s);       /**<
         * \~english @brief s = 1..255: starts it with about s seconds; s = 0: starts nothing.
         *           1 = it runs after the call, also one that runs from reset
         * \~korean  @brief s = 1..255이면 약 s초로 시작하고 s = 0이면 시작하지 않는다.
         *           리셋 때부터 동작한 경우를 포함해 호출 후 동작 중이면 1이다.
         */
};
#if KW_DT_HAS_WATCHDOG
KW_INLINE void kw_wdt_feed(void)
{
    if (kw_dev_is(KW_DEV_WATCHDOG, KW_CLASS_WATCHDOG))
        KW_API(KW_DEV_WATCHDOG, struct kw_wdt_ops)->feed(KW_DEV_WATCHDOG);
}
KW_INLINE int kw_wdt_arm(uint32_t s)
{
    return kw_dev_is(KW_DEV_WATCHDOG, KW_CLASS_WATCHDOG)
        ? KW_API(KW_DEV_WATCHDOG, struct kw_wdt_ops)->arm(KW_DEV_WATCHDOG, s) : 0;
}
#else
KW_INLINE void kw_wdt_feed(void) { }
KW_INLINE int  kw_wdt_arm(uint32_t s) { (void)s; return 0; }
#endif
#endif

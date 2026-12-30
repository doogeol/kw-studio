/**
 * @file
 * \~english @brief kw-bl1, class watchdog.
 *           The callers name no device, because every loop that waits serves the watchdog: it is the one the board calls
 *           kw,watchdog. Without one both functions are empty.
 * \~korean  @brief kw-bl1의 watchdog 클래스다.
 *           대기 루프마다 watchdog을 갱신하므로 호출자는 장치를 지정하지 않고 보드가 kw,watchdog으로 지정한 장치를 쓴다. 장치가
 *           없으면 두 함수 모두 아무 일도 하지 않는다.
 */
#ifndef KW_DRIVERS_WATCHDOG_H
#define KW_DRIVERS_WATCHDOG_H
#include <kw/class.h>

struct kw_wdt_ops {
    void (*feed)(const struct kw_device *dev);                          /**<
         * \~english @brief serves a running watchdog
         * \~korean  @brief 실행 중인 watchdog을 갱신한다.
         */
    int  (*arm)(const struct kw_device *dev, uint32_t s);               /**<
         * \~english @brief s = 1..255: starts it with about s seconds; s = 0 starts nothing.
         *           1 = a watchdog runs after the call
         * \~korean  @brief s = 1..255이면 약 s초로 시작하고 s = 0이면 시작하지 않는다.
         *           반환값 1은 호출 후 watchdog이 동작 중이라는 뜻이다.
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
    return kw_dev_is(KW_DEV_WATCHDOG, KW_CLASS_WATCHDOG) ? KW_API(KW_DEV_WATCHDOG, struct kw_wdt_ops)->arm(KW_DEV_WATCHDOG, s) : -1;
}
#else
KW_INLINE void kw_wdt_feed(void)
{
}

KW_INLINE int kw_wdt_arm(uint32_t s)
{
    (void)s;
    return 0;
}
#endif
#endif

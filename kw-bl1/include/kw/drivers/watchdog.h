/* kw-bl1, class watchdog. The callers name no device, because every loop that waits serves the watchdog: it is the one the
 * board calls kw,watchdog. Without one both functions are empty. */
#ifndef KW_DRIVERS_WATCHDOG_H
#define KW_DRIVERS_WATCHDOG_H
#include <devicetree_generated.h>

struct kw_wdt_ops {
    void (*feed)(const struct kw_device *dev);                          /* serves a running watchdog */
    int  (*arm)(const struct kw_device *dev, uint32_t s);               /* s = 1..255: starts it with about s seconds; s = 0
                                                                         * starts nothing. 1 = a watchdog runs after the call */
};

#if KW_DT_HAS_WATCHDOG
KW_INLINE void kw_wdt_feed(void)
{
    KW_API(KW_DEV_WATCHDOG, struct kw_wdt_ops)->feed(KW_DEV_WATCHDOG);
}

KW_INLINE int kw_wdt_arm(uint32_t s)
{
    return KW_API(KW_DEV_WATCHDOG, struct kw_wdt_ops)->arm(KW_DEV_WATCHDOG, s);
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

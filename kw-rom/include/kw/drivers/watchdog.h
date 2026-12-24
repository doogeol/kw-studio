/* kw-rom: device class "watchdog". Its users name no device, because every wait loop calls it; a board without a watchdog has
 * empty functions here. */
#ifndef KW_DRIVERS_WATCHDOG_H
#define KW_DRIVERS_WATCHDOG_H
#include <devicetree_generated.h>
#include <kw/device.h>

struct kw_wdt_ops {
    void (*feed)(const struct kw_device *dev);          /* serves a running watchdog */
    int  (*arm)(const struct kw_device *dev, uint32_t s);       /* s = 1..255: starts it with about s seconds; s = 0: starts
                                                         * nothing. 1 = it runs after the call, also one that runs from reset */
};
#if KW_DT_HAS_WATCHDOG
KW_INLINE void kw_wdt_feed(void) { KW_API(KW_DEV_WATCHDOG, struct kw_wdt_ops)->feed(KW_DEV_WATCHDOG); }
KW_INLINE int  kw_wdt_arm(uint32_t s) { return KW_API(KW_DEV_WATCHDOG, struct kw_wdt_ops)->arm(KW_DEV_WATCHDOG, s); }
#else
KW_INLINE void kw_wdt_feed(void) { }
KW_INLINE int  kw_wdt_arm(uint32_t s) { (void)s; return 0; }
#endif
#endif

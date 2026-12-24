/* kw-bl1, class clock: the clock controller that the board calls kw,clock; the caller names no device. Without one the clock of
 * the reset stays. */
#ifndef KW_DRIVERS_CLOCK_H
#define KW_DRIVERS_CLOCK_H
#include <devicetree_generated.h>

struct kw_clock_ops {
    uint32_t (*init)(const struct kw_device *dev);      /* PLL and dividers, with a bounded wait: the CPU clock in Hz, 0 = unchanged */
};

#if KW_DT_HAS_CLOCK
KW_INLINE uint32_t kw_clock_init(void)
{
    return KW_API(KW_DEV_CLOCK, struct kw_clock_ops)->init(KW_DEV_CLOCK);
}
#else
KW_INLINE uint32_t kw_clock_init(void)
{
    return 0u;
}
#endif
#endif

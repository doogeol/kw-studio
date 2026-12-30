/**
 * @file
 * \~english @brief kw-bl1, class clock: the clock controller that the board calls kw,clock; the caller names no device.
 *           Without one the clock of the reset stays.
 * \~korean  @brief kw-bl1의 clock 클래스다.
 *           보드가 kw,clock으로 지정한 클록 컨트롤러를 쓰므로 호출자는 장치를 지정하지 않는다. 컨트롤러가 없으면 리셋 시의 클록을
 *           유지한다.
 */
#ifndef KW_DRIVERS_CLOCK_H
#define KW_DRIVERS_CLOCK_H
#include <kw/class.h>

struct kw_clock_ops {
    uint32_t (*init)(const struct kw_device *dev);      /**<
         * \~english @brief PLL and dividers, with a bounded wait: the CPU clock in Hz, 0 = unchanged
         * \~korean  @brief 대기 시간을 제한해 PLL과 분주기를 설정한다.
         *           CPU 클록을 Hz로 반환하며 0이면 바뀌지 않았다.
         */
};

#if KW_DT_HAS_CLOCK
KW_INLINE uint32_t kw_clock_init(void)
{
    return kw_dev_is(KW_DEV_CLOCK, KW_CLASS_CLOCK) ? KW_API(KW_DEV_CLOCK, struct kw_clock_ops)->init(KW_DEV_CLOCK) : 0u;
}
#else
KW_INLINE uint32_t kw_clock_init(void)
{
    return 0u;
}
#endif
#endif

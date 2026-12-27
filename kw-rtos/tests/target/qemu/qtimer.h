/* The APB timer of Arm's CMSDK (DDI 0479D, 4.2) as a test device of class "test" (tests/drivers/core/regtest.h): an operation
 * is a count down to 0, at whose end the device raises its line.
 * Arm CMSDK의 APB 타이머(DDI 0479D, 4.2)를 "test" 클래스의 테스트 장치(tests/drivers/core/regtest.h)로 쓴다. 한 연산은 0까지
 * 내려 세는 것이며 끝나면 장치가 라인에 인터럽트를 발생시킨다. */
#ifndef QTIMER_H
#define QTIMER_H

#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/linker.h>
#include <kw/reg.h>

#define QT_CTRL      0x0u
#define QT_CTRL_EN      KW_BIT(0)
#define QT_CTRL_IRQ_EN  KW_BIT(3)
#define QT_VALUE     0x4u
#define QT_RELOAD    0x8u
#define QT_INT       0xCu           /* read: request, write 1: clear / 읽으면 요청을 확인하고 1을 쓰면 지운다 */

struct qtimer_data {
    struct kw_drv_wait wait;
    kw_drv_mutex_t lock;
    kw_drv_spin_t irq_lock;
    uint32_t irqs, polls;           /* calls of the handler that found work: from the vector, from elsewhere
                                     * 처리할 일을 찾은 핸들러의 호출 횟수를 벡터에서 온 경우와 그 외로 나눈다 */
    uint8_t deaf;                   /* 1: the handler no longer clears the request and says "no work"
                                     * 1이면 핸들러는 더 이상 요청을 지우지 않고 "할 일 없음"을 반환한다 */
};

struct kw_test_ops {
    int (*run)(const struct kw_device *dev, uint32_t cycles, uint32_t timeout_us);
};

/* Counts `cycles` and waits for the end. KW_OK, KW_ETIMEOUT, KW_ENODEV. Thread, boot.
 * `cycles`만큼 세고 끝날 때까지 기다린다. KW_OK, KW_ETIMEOUT, KW_ENODEV를 반환한다. 스레드와 부트 문맥에서 호출한다. */
KW_THIN int kw_test_run(const struct kw_device *dev, uint32_t cycles, uint32_t timeout_us);
#ifndef KW_MODULE_BUILD
KW_THIN int kw_test_run(const struct kw_device *dev, uint32_t cycles, uint32_t timeout_us)
{
    return KW_API(dev, struct kw_test_ops)->run(dev, cycles, timeout_us);
}
#endif

#endif /* QTIMER_H / QTIMER_H 끝 */

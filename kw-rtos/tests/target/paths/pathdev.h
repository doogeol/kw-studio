/* A device of class "test" whose operations do nothing, so that the instructions of a call are those of the way to the
 * driver.
 * "test" 클래스 장치의 연산은 아무 일도 하지 않는다. 따라서 호출에 든 명령어는 드라이버까지 가는 경로의 명령어뿐이다. */
#ifndef PATHDEV_H
#define PATHDEV_H

#include <kw/device.h>
#include <kw/linker.h>

struct kw_trig;

struct pathdev_data {
    struct kw_trig *trig;               /* its next frame starts in the interrupt handler; NULL: none
                                         * 다음 프레임은 인터럽트 핸들러에서 시작한다. NULL이면 없다 */
    uint32_t handled;                   /* calls of the interrupt handler / 인터럽트 핸들러 호출 횟수 */
    uint32_t value;                     /* last argument of kw_path_set() / kw_path_set()에 마지막으로 전달한 인수 */
};

struct kw_test_ops {
    int (*set)(const struct kw_device *dev, uint32_t value);
};

/* Hands the value to the driver. KW_OK. Any context.
 * 값을 드라이버에 넘긴다. KW_OK를 반환한다. 모든 문맥에서 호출할 수 있다. */
KW_THIN int kw_path_set(const struct kw_device *dev, uint32_t value);
#ifndef KW_MODULE_BUILD
KW_THIN int kw_path_set(const struct kw_device *dev, uint32_t value)
{
    return KW_API(dev, struct kw_test_ops)->set(dev, value);
}
#endif

#endif /* PATHDEV_H / PATHDEV_H 끝 */

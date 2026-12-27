/* The class of the example in doc/drivers/model.md, and the data of its driver. The number and the name of the class are those
 * that the tree keeps for tests: struct kw_test_ops. The hardware is INVENTED.
 * doc/drivers/model.md 예제의 클래스와 드라이버 데이터다. 클래스 번호와 이름은 트리에서 테스트에 할당한 struct kw_test_ops의
 * 것을 쓴다. 하드웨어는 가상이다. */
#ifndef DOCLAMP_H
#define DOCLAMP_H

#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/linker.h>

/* doc:begin class */
struct kw_test_ops {                                        /* what a driver of the class can do
                                                             * 이 클래스의 드라이버가 할 수 있는 일 */
    int (*set)(const struct kw_device *dev, uint32_t level);        /* mandatory: comes first / 필수이므로 맨 앞에 둔다. */
    int (*get)(const struct kw_device *dev, uint32_t *level);       /* optional: may be NULL / 선택 사항이라 NULL일 수 있다. */
};

KW_THIN int kw_lamp_set(const struct kw_device *dev, uint32_t level);
KW_THIN int kw_lamp_get(const struct kw_device *dev, uint32_t *level);

#ifndef KW_MODULE_BUILD
KW_THIN int kw_lamp_set(const struct kw_device *dev, uint32_t level)
{
    return KW_API(dev, struct kw_test_ops)->set(dev, level);        /* the one jump / 한 번의 점프 */
}
KW_THIN int kw_lamp_get(const struct kw_device *dev, uint32_t *level)
{
    const struct kw_test_ops *ops = KW_API(dev, struct kw_test_ops);

    return ops->get != NULL ? ops->get(dev, level) : KW_ENOTSUP;
}
#endif
/* doc:end class */

struct doclamp_data {
    kw_drv_mutex_t lock;
};

#endif /* DOCLAMP_H / DOCLAMP_H 헤더 가드 끝 */

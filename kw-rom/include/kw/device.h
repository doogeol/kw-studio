/**
 * @file
 * \~english @brief kw-rom: the device object.
 *           scripts/kwdtgen.py writes one for every device that the board enables, and the structures that the drivers find
 *           behind cfg.
 *
 *           A device has no state here: a driver keeps what it needs in static variables, so there is one device of each driver.
 *           Objects and tables are const, that is, in the ROM. Nothing is initialised by itself: the boot flow calls init where
 *           it needs it.
 * \~korean  @brief kw-rom의 장치 객체다.
 *           scripts/kwdtgen.py가 보드에서 활성화한 장치마다 객체와 드라이버가 cfg로 참조할 구조체를 만든다. 상태는 객체 대신
 *           드라이버가 정적 변수에 보관하므로 드라이버당 장치는 하나다. 객체와 테이블은 const로 ROM에 둔다. 자동 초기화는 없고
 *           부팅 과정에서 필요할 때 init을 호출한다.
 */
#ifndef KW_DEVICE_H
#define KW_DEVICE_H
#include <stdint.h>

struct kw_device {
    const void *api;                    /**<
         * \~english @brief const struct kw_<class>_ops * of the driver that serves the device
         * \~korean  @brief 장치를 담당하는 드라이버의 const struct kw_<class>_ops *
         */
    const void *cfg;                    /**<
         * \~english @brief const struct <driver>_cfg *, never NULL
         * \~korean  @brief const struct <driver>_cfg *로 NULL일 수 없다.
         */
};
#define KW_API(dev, type) ((const type *)(dev)->api)
#define KW_INLINE static inline __attribute__((always_inline))

/**
 * \~english @brief The device of a role that the board does not fill.
 *           Declared and never defined: code behind a constant that is 0 still compiles, and a use that the compiler could not
 *           remove is an error of the linker.
 * \~korean  @brief 보드에서 해당 역할을 맡을 장치가 없을 때 쓴다.
 *           선언만 하고 정의하지 않는다. 0인 상수 조건 아래 코드도 컴파일되지만 컴파일러가 제거하지 못한 사용처는 링크 오류가
 *           난다.
 */
extern const struct kw_device kw_dev_absent;
#endif

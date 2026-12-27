/**
 * @file
 * \~english @brief kw-bl1: a device object.
 *           scripts/kwdtgen.py writes one for every device that the board enables: which driver serves it, and the numbers of its
 *           node in the devicetree. A driver needs no registration and no memory for it: polling only, and state, if there is
 *           any, lies in statics of the driver, which therefore serves one device.
 * \~korean  @brief kw-bl1의 장치 객체다.
 *           scripts/kwdtgen.py가 보드에서 활성화한 장치마다 담당 드라이버와 devicetree 노드의 수치를 기록한다. 드라이버를
 *           등록하거나 등록용 메모리를 둘 필요가 없다. 폴링만 하며 상태가 있으면 드라이버의 정적 변수에 두므로 한 드라이버가 장치
 *           하나를 맡는다.
 */
#ifndef KW_DEVICE_H
#define KW_DEVICE_H
#include <stdint.h>

struct kw_device {                      /**<
     * \~english @brief const; 8 bytes on a 32-bit CPU
     * \~korean  @brief const이며 32비트 CPU에서는 8바이트다.
     */
    const void *api;                    /**<
         * \~english @brief const struct kw_<class>_ops * of the driver that serves the device
         * \~korean  @brief 장치를 담당하는 드라이버의 const struct kw_<class>_ops *
         */
    const void *cfg;                    /**<
         * \~english @brief const struct <driver>_cfg *, written by the generator; never NULL
         * \~korean  @brief 생성기가 작성한 const struct <driver>_cfg *로 NULL일 수 없다.
         */
};
#define KW_API(dev, type) ((const type *)(dev)->api)
#define KW_INLINE static inline __attribute__((always_inline))

/**
 * \~english @brief Stands for a device the board does not have: declared, never defined.
 *           Code behind a KW_DT_* fact that is 0 compiles with it and is dropped; a use that is left over is an error of the
 *           linker.
 * \~korean  @brief 보드에 없는 장치를 나타낸다.
 *           선언만 하고 정의하지 않는다. KW_DT_* 값이 0인 조건 아래의 코드는 이 선언으로 컴파일된 뒤 제거된다. 사용처가 남아
 *           있으면 링크 오류가 난다.
 */
extern const struct kw_device kw_dev_absent;
#endif

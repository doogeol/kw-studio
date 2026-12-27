/* Driver xpmic: a device on an I2C bus with 256 registers of 8 bits, "kw,placeholder-pmic". THE DEVICE IS INVENTED: it is
 * the pattern for the driver of a chip on a bus, which knows its bus and its address from the devicetree and has no class
 * of its own.
 * xpmic 드라이버는 8비트 레지스터 256개를 가진 I2C 장치 "kw,placeholder-pmic"용이다. 이 가상 장치는 자체 클래스 없이
 * devicetree에서 버스와 주소를 얻는 칩 드라이버의 예다. */
#ifndef DRV_XPMIC_H
#define DRV_XPMIC_H

#include <stdint.h>
#include <kw/device.h>

/* Reads register reg into *value. KW_OK; KW_ENODEV: the device or its bus is not ready, or the chip does not answer; else
 * as kw_i2c_transfer(). Thread or boot.
 * 레지스터 reg를 읽어 *value에 넣는다. 성공은 KW_OK, 장치나 버스가 준비되지 않았거나 칩이 응답하지 않으면 KW_ENODEV다.
 * 나머지는 kw_i2c_transfer()와 같다. 스레드나 부팅 중에 호출한다. */
int xpmic_reg_read(const struct kw_device *dev, uint8_t reg, uint8_t *value);
/* Writes value into register reg. Results and contexts as xpmic_reg_read().
 * 레지스터 reg에 value를 쓴다. 결과와 호출 문맥은 xpmic_reg_read()와 같다. */
int xpmic_reg_write(const struct kw_device *dev, uint8_t reg, uint8_t value);

#endif /* DRV_XPMIC_H / DRV_XPMIC_H 헤더 가드 */

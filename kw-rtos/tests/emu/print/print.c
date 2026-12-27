/* Below the print functions for test_print.py: a kw_serial_write_text() that hands its text to the host in two stores, and
 * a line lock that costs nothing, so that next to nothing of the measured time is their own.
 * test_print.py의 출력 함수 아래에서 쓰는 코드다. kw_serial_write_text()는 저장 두 번으로 텍스트를 호스트에 넘기고 라인 잠금은
 * 비용이 없다. 두 동작 자체는 측정 시간에 거의 영향을 주지 않는다. */
#include <kw/device.h>
#include "devicetree_generated.h"
#include <kw/drivers/serial.h>

#define PORT ((volatile uint32_t *)0x40002000)          /* +0: address of the text; +4: length, the host takes it now
                                                         * +0은 텍스트 주소, +4는 길이다. 길이를 쓰면 호스트가 가져간다. */

int test_main(void);

const struct kw_device kw_dev_uart0 = { 0 };

int kw_serial_write_text(const struct kw_device *dev, const char *buf, uint32_t len)
{
    if (dev != &kw_dev_uart0)
        return KW_ENODEV;
    PORT[0] = (uint32_t)buf;
    PORT[1] = len;
    return (int)len;
}

int kw_serial_line_lock(void) { return 0; }
void kw_serial_line_unlock(int held) { (void)held; }

int test_main(void)
{
    return 0;
}

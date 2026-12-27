/* The invented UART "acme,uart": just enough of a driver for the examples of the devicetree pages.
 * 가상의 UART "acme,uart"다. devicetree 문서 예제에 필요한 만큼만 드라이버를 구현한다. */
#include <kw/dtcfg/acme_uart.h>

static int acme_uart_probe(const struct kw_device *dev)
{
    const struct acme_uart_cfg *cfg = dev->cfg;

    return cfg->baud != 0u ? KW_ENODEV : KW_OK;     /* no such hardware / 그런 하드웨어는 없다. */
}
static int acme_uart_isr(const struct kw_device *dev) { (void)dev; return 0; }

/* TEMPORARY: the header of class "serial" is not written yet; it brings this structure.
 * 임시 선언이다. 이 구조체를 제공할 "serial" 클래스 헤더가 아직 없다. */
struct kw_serial_ops {
    int (*absent)(const struct kw_device *dev);
};
const struct kw_serial_ops acme_uart_api = { .absent = acme_uart_probe };
const struct kw_driver kw_drv_acme_uart = { .isr = acme_uart_isr, .probe = acme_uart_probe, .api = &acme_uart_api };

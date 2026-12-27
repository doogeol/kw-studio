/* A serial driver of a root outside the tree, for the tests of derived chips and boards: it compiles and links, and its
 * devices answer "no such device".
 * 파생 칩과 보드 테스트용으로 트리 외부 루트에 둔 직렬 드라이버다. 컴파일과 링크가 되며 장치는 "해당 장치 없음"으로 응답한다. */
#include "serial/acme_uart.h"
#include <kw/dtcfg/acme_uart.h>

static uint32_t acme_uart_fifo_fill(const struct kw_device *dev, const uint8_t *buf, uint32_t len)
{
    (void)dev; (void)buf; (void)len;
    return 0;
}

static uint32_t acme_uart_fifo_read(const struct kw_device *dev, uint8_t *buf, uint32_t len, uint32_t *status)
{
    (void)dev; (void)buf; (void)len;
    *status = 0;
    return 0;
}

static int acme_uart_configure(const struct kw_device *dev, const struct kw_uart_config *cfg)
{
    (void)dev; (void)cfg;
    return KW_ENOTSUP;
}

static int acme_uart_probe(const struct kw_device *dev) { (void)dev; return KW_ENODEV; }
static int acme_uart_isr(const struct kw_device *dev) { (void)dev; return 0; }

const struct kw_serial_ops acme_uart_api = {
    .fifo_fill = acme_uart_fifo_fill, .fifo_read = acme_uart_fifo_read, .configure = acme_uart_configure,
};
const struct kw_driver kw_drv_acme_uart = { .isr = acme_uart_isr, .probe = acme_uart_probe, .api = &acme_uart_api };

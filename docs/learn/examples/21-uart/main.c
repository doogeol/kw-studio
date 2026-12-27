#include <kw/drivers/serial.h>
#include "lesson.h"

int run_lesson(void)
{
    const struct kw_device *port = kw_dev_find("uart0");
    if (!port || port != kw_console_dev())
        return KW_ENODEV;
    int r = kw_dev_get(port);
    if (r != KW_OK)
        return r;

    struct kw_uart_config cfg;
    r = kw_serial_get_config(port, &cfg);
    if (r == KW_OK)
        r = kw_serial_printf(port, "uart0 = 콘솔, %lu bit/s\n", (unsigned long)cfg.baud);
    kw_dev_put(port);
    return r < 0 ? r : KW_OK;
}

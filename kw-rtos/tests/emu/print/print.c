/* Below the print functions for test_print.py: a kw_serial_write_text() that hands its text to the host in two stores, and
 * a line lock that costs nothing, so that next to nothing of the measured time is their own. */
#include <kw/device.h>
#include "devicetree_generated.h"
#include <kw/drivers/serial.h>

#define PORT ((volatile uint32_t *)0x40002000)          /* +0: address of the text; +4: length, the host takes it now */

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

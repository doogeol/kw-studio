/* The console (kw/console.h): polled output on the device of /chosen/stdout-path, and the output of a fault. */
#include "devicetree_generated.h"
#include <kw/console.h>

#if defined(KW_DT_CONSOLE)

void kw_console_putc(char c)
{
    (void)kw_serial_write_polled(KW_DT_CONSOLE, &c, 1u);
}

void kw_console_puts(const char *s)
{
    uint32_t n = 0;

    while (s[n] != '\0')
        n++;
    kw_console_write(s, n);
}

/* ---- the output of a fault ------------------------------------------------------------------------ */
/* No lock on this path: the faulted code may hold the lock of the port. On several cores an access here can therefore
 * collide with one of another core; the price is a damaged character. The mark `panic` is a byte of its own, which only the
 * two functions below and the probe write. */
#define FAULT_STEP_US 50u
#define FAULT_STEPS   400u              /* 20 ms without room: the character is dropped */

void kw_console_fault_putc(void *ctx, char c)
{
    const struct kw_device *dev = KW_DT_CONSOLE;
    struct kw_serial_port *p = dev->data;
    uint8_t b = (uint8_t)c;
    uint32_t n;

    (void)ctx;
    if (!kw_dev_is_ready(dev))
        return;                         /* the clock of the block may be off */
    if (p->panic == 0u) {
        p->panic = 1;
        if ((p->flags & KW_SERIAL_PF_IRQ) != 0u)
            kw_uart_tx_irq(dev, 0);
    }
    for (n = 0; kw_uart_fifo_fill(dev, &b, 1u) == 0u && n < FAULT_STEPS; n++)
        kw_drv_udelay(FAULT_STEP_US);
}

void kw_console_fault_end(void)
{
    struct kw_serial_port *p = KW_DT_CONSOLE->data;

    p->panic = 0;
}

#endif

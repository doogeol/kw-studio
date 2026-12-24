/* A shell over a serial device (kw/serial_shell.h). It is a source of the class, not of the component `shell`: a set
 * without a serial device then has no reference to the class. */
#include <kw/kw_config.h>

#if KW_CFG_SHELL
#include <kw/drivers/serial.h>
#include <kw/serial_shell.h>

/* Pause after an answer that is no time-out: at least one tick. */
#define RETRY_TICKS KW_MS(100)

static int serial_getc(void *ctx, uint32_t timeout)
{
    uint8_t c;
    int r = kw_serial_read(ctx, &c, 1u, timeout);

    if (r > 0)
        return c;
    if (r != KW_ETIMEOUT && r != KW_EAGAIN)
        (void)kw_thread_sleep(RETRY_TICKS);
    return r;
}

static void serial_putc(void *ctx, char c)
{
    (void)kw_serial_write_atomic(ctx, &c, 1u);
}

int kw_shell_serial_io(kw_shell_io_t *io, const struct kw_device *dev)
{
    io->getc = serial_getc;
    io->putc = serial_putc;
    io->ctx = (void *)(uintptr_t)dev;   /* the two functions above take it as const again */
    return KW_OK;
}
#endif

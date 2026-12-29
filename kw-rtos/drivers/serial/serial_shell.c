/* A shell over a serial device (kw/serial_shell.h). It is a source of the class, not of the component `shell`: a set
 * without a serial device then has no reference to the class.
 * 직렬 장치를 이용하는 셸(kw/serial_shell.h). 직렬 장치가 없는 구성에서 이 클래스를 참조하지 않도록 `shell` 구성 요소가 아닌
 * 클래스의 소스로 둔다. */
#include <kw/kw_config.h>

#if KW_CFG_SHELL
#include <kw/drivers/serial.h>
#include <kw/serial_shell.h>

/* Pause after an answer that is no time-out: at least one tick.
 * 시간 초과 이외의 응답 뒤 최소 한 틱을 쉰다. */
#define RETRY_TICKS KW_MS(100)

static int serial_read(void *ctx, void *buf, uint32_t len, uint32_t timeout)
{
    int r = kw_serial_read(ctx, buf, len, timeout);

    if (r <= 0 && r != KW_ETIMEOUT && r != KW_EAGAIN)
        (void)kw_thread_sleep(RETRY_TICKS);
    return r;
}

static int serial_getc(void *ctx, uint32_t timeout)
{
    uint8_t c;
    int r = serial_read(ctx, &c, 1u, timeout);

    return r > 0 ? c : r;
}

static void serial_putc(void *ctx, char c)
{
    (void)kw_serial_write_atomic(ctx, &c, 1u);
}

#if KW_SHELL_WRITE
static void serial_write(void *ctx, const char *text, uint32_t len)
{
    (void)kw_serial_write_atomic(ctx, text, len);
}
#endif

int kw_shell_serial_io(kw_shell_io_t *io, const struct kw_device *dev)
{
    if (io == NULL || !KW_DEVICE_IS(SERIAL, dev))
        return KW_EINVAL;
    io->getc = serial_getc;
    io->putc = serial_putc;
    io->ctx = (void *)(uintptr_t)dev;   /* the functions above take it as const again / 위 함수들이 다시 const로 받는다. */
#if KW_SHELL_WRITE
    io->write = serial_write;
#endif
#if KW_CFG_UPDATE_SHELL
    io->read = serial_read;
#endif
    return KW_OK;
}
#endif

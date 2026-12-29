/* kw-rtos: formatted text to a serial device and to the console (kw/fmt.h). Component print.
 * kw-rtos에서 서식 있는 텍스트를 직렬 장치와 콘솔로 출력한다(kw/fmt.h). print 컴포넌트다. */
#include "devicetree_generated.h"
#include <kw/fmt.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#include <kw/kw_export.h>

KW_EXPORT_HEADER(text, "kw/fmt.h");

#if KW_CFG_DRIVER_MODEL
#include <kw/drivers/serial.h>
#ifdef KW_DT_CLASS_SERIAL
#define HAVE_SERIAL (KW_DT_CLASS_SERIAL > 0)
#endif
#endif
#ifndef HAVE_SERIAL
#define HAVE_SERIAL 0
#endif

#if HAVE_SERIAL

static int put_serial(void *ctx, const char *buf, uint32_t len)
{
    return kw_serial_write_text(ctx, buf, len);
}

int kw_serial_vprintf(const struct kw_device *dev, const char *fmt, va_list ap)
{
    kw_print_fn writer = KW_DEVICE_IS(SERIAL, dev) ? put_serial : NULL;
    int held = writer != NULL ? kw_serial_line_lock() : 0;
    int n = kw_vprint(writer, (void *)(uintptr_t)dev, fmt, ap);

    kw_serial_line_unlock(held);
    return n;
}
KW_EXPORT_ATTR(text, kw_serial_vprintf, kw_serial_vprintf, "nodecl");       /* va_list / va_list 형식 */

int kw_serial_printf(const struct kw_device *dev, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = kw_serial_vprintf(dev, fmt, ap);
    va_end(ap);
    return n;
}
KW_EXPORT(text, kw_serial_printf);

#elif KW_CFG_DRIVER_MODEL
/* No serial device, so the serial class is not in the image and no program file can use one: only an application of the
 * firmware that asks for the console links with this.
 * 직렬 장치가 없어 이미지에 serial 클래스가 없고 프로그램 파일에서도 쓸 수 없다. 콘솔을 요청하는 펌웨어 애플리케이션만 여기에
 * 링크된다. */
const struct kw_device *kw_console_dev(void)
{
    return NULL;
}
#endif

int kw_printf(const char *fmt, ...)
{
#if HAVE_SERIAL && defined(KW_DT_CONSOLE)
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = kw_serial_vprintf(KW_DT_CONSOLE, fmt, ap);
    va_end(ap);
    return n;
#else
    (void)fmt;
    return KW_ENODEV;
#endif
}
KW_EXPORT(text, kw_printf);

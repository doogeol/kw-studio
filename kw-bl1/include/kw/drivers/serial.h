/* kw-bl1, class serial: a UART, 8N1, polled, for the recovery stream. */
#ifndef KW_DRIVERS_SERIAL_H
#define KW_DRIVERS_SERIAL_H
#include <kw/device.h>

struct kw_uart_ops {
    void (*init)(const struct kw_device *dev);                          /* and drops what was received before */
    void (*putc)(const struct kw_device *dev, uint32_t c);
    void (*flush)(const struct kw_device *dev);                         /* until the last stop bit is out, at most 10 ms */
    int  (*getc)(const struct kw_device *dev, uint32_t ms);             /* 0..255, or -1 after at least ms milliseconds */
};

KW_INLINE void kw_uart_init(const struct kw_device *dev)
{
    KW_API(dev, struct kw_uart_ops)->init(dev);
}

KW_INLINE void kw_uart_putc(const struct kw_device *dev, uint32_t c)
{
    KW_API(dev, struct kw_uart_ops)->putc(dev, c);
}

KW_INLINE void kw_uart_flush(const struct kw_device *dev)
{
    KW_API(dev, struct kw_uart_ops)->flush(dev);
}

KW_INLINE int kw_uart_getc(const struct kw_device *dev, uint32_t ms)
{
    return KW_API(dev, struct kw_uart_ops)->getc(dev, ms);
}
#endif

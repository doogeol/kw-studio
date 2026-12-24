/* kw-rom: device class "serial": a UART, polled. The two waits for the transmitter are bounded by 10 ms each and serve the
 * watchdog. */
#ifndef KW_DRIVERS_SERIAL_H
#define KW_DRIVERS_SERIAL_H
#include <kw/device.h>

struct kw_uart_ops {
    void (*init)(const struct kw_device *dev);          /* line format of the devicetree; empties the receiver */
    void (*putc)(const struct kw_device *dev, uint32_t c);      /* the byte is dropped if the UART never gets ready */
    int  (*getc)(const struct kw_device *dev, uint32_t ms);     /* 0..255, or -1 after at least ms milliseconds; serves the
                                                                 * watchdog */
    void (*flush)(const struct kw_device *dev);         /* returns when the stop bit of the last byte has left, FIFO and
                                                         * shifter empty */
};
KW_INLINE void kw_uart_init(const struct kw_device *dev) { KW_API(dev, struct kw_uart_ops)->init(dev); }
KW_INLINE void kw_uart_putc(const struct kw_device *dev, uint32_t c) { KW_API(dev, struct kw_uart_ops)->putc(dev, c); }
KW_INLINE int  kw_uart_getc(const struct kw_device *dev, uint32_t ms) { return KW_API(dev, struct kw_uart_ops)->getc(dev, ms); }
KW_INLINE void kw_uart_flush(const struct kw_device *dev) { KW_API(dev, struct kw_uart_ops)->flush(dev); }
#endif

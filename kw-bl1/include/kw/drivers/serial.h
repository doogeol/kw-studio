/**
 * @file
 * \~english @brief kw-bl1, class serial: a UART, 8N1, polled, for the recovery stream.
 * \~korean  @brief kw-bl1의 serial 클래스다.
 *           복구 스트림에 쓰는 8N1 UART를 폴링한다.
 */
#ifndef KW_DRIVERS_SERIAL_H
#define KW_DRIVERS_SERIAL_H
#include <kw/class.h>

struct kw_uart_ops {
    void (*init)(const struct kw_device *dev);                          /**<
         * \~english @brief and drops what was received before
         * \~korean  @brief 이전에 받은 데이터도 버린다.
         */
    void (*putc)(const struct kw_device *dev, uint32_t c);
    void (*flush)(const struct kw_device *dev);                         /**<
         * \~english @brief until the last stop bit is out, at most 10 ms
         * \~korean  @brief 마지막 정지 비트가 나갈 때까지 최대 10 ms 기다린다.
         */
    int  (*getc)(const struct kw_device *dev, uint32_t ms);             /**<
         * \~english @brief 0..255, or -1 after at least ms milliseconds
         * \~korean  @brief 0..255를 반환하며 최소 ms밀리초가 지나면 -1을 반환할 수 있다.
         */
};

KW_INLINE void kw_uart_init(const struct kw_device *dev)
{
    if (kw_dev_is(dev, KW_CLASS_SERIAL))
        KW_API(dev, struct kw_uart_ops)->init(dev);
}

KW_INLINE void kw_uart_putc(const struct kw_device *dev, uint32_t c)
{
    if (kw_dev_is(dev, KW_CLASS_SERIAL))
        KW_API(dev, struct kw_uart_ops)->putc(dev, c);
}

KW_INLINE void kw_uart_flush(const struct kw_device *dev)
{
    if (kw_dev_is(dev, KW_CLASS_SERIAL))
        KW_API(dev, struct kw_uart_ops)->flush(dev);
}

KW_INLINE int kw_uart_getc(const struct kw_device *dev, uint32_t ms)
{
    return kw_dev_is(dev, KW_CLASS_SERIAL) ? KW_API(dev, struct kw_uart_ops)->getc(dev, ms) : -1;
}
#endif

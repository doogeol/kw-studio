/**
 * @file
 * \~english @brief kw-rom: device class "serial": a UART, polled.
 *           The two waits for the transmitter are bounded by 10 ms each and serve the watchdog.
 * \~korean  @brief kw-rom의 serial 장치 클래스다.
 *           UART를 폴링한다. 송신기를 두 번 기다리며 각각 최대 10 ms 동안 기다리고 watchdog을 갱신한다.
 */
#ifndef KW_DRIVERS_SERIAL_H
#define KW_DRIVERS_SERIAL_H
#include <kw/class.h>

struct kw_uart_ops {
    void (*init)(const struct kw_device *dev);          /**<
         * \~english @brief line format of the devicetree; empties the receiver
         * \~korean  @brief devicetree의 회선 형식을 쓰고 수신기를 비운다.
         */
    void (*putc)(const struct kw_device *dev, uint32_t c);      /**<
         * \~english @brief the byte is dropped if the UART never gets ready
         * \~korean  @brief UART가 끝내 준비되지 않으면 해당 바이트를 버린다.
         */
    int  (*getc)(const struct kw_device *dev, uint32_t ms);     /**<
         * \~english @brief 0..255, or -1 after at least ms milliseconds; serves the watchdog
         * \~korean  @brief 0..255 또는 최소 ms밀리초 후 -1을 반환한다.
         *           watchdog을 갱신한다.
         */
    void (*flush)(const struct kw_device *dev);         /**<
         * \~english @brief returns when the stop bit of the last byte has left, FIFO and shifter empty
         * \~korean  @brief 마지막 바이트의 정지 비트가 나가고 FIFO와 시프트 레지스터가 비면 반환한다.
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
KW_INLINE int kw_uart_getc(const struct kw_device *dev, uint32_t ms)
{
    return kw_dev_is(dev, KW_CLASS_SERIAL) ? KW_API(dev, struct kw_uart_ops)->getc(dev, ms) : -1;
}
KW_INLINE void kw_uart_flush(const struct kw_device *dev)
{
    if (kw_dev_is(dev, KW_CLASS_SERIAL))
        KW_API(dev, struct kw_uart_ops)->flush(dev);
}
#endif

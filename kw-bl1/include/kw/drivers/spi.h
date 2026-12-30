/**
 * @file
 * \~english @brief kw-bl1, class spi: a SPI controller as master, mode 0, one byte at a time, one chip select.
 * \~korean  @brief kw-bl1의 spi 클래스다.
 *           SPI 컨트롤러를 마스터로 쓰며 모드 0에서 한 번에 한 바이트씩 전송한다. 칩 선택 신호는 하나다.
 */
#ifndef KW_DRIVERS_SPI_H
#define KW_DRIVERS_SPI_H
#include <kw/class.h>

#define KW_SPI_TIMEOUT 0xFFFFFFFFu       /**<
     * \~english @brief no byte came within 10 ms
     * \~korean  @brief 10 ms 안에 바이트가 들어오지 않았다.
     */

struct kw_spi_ops {
    void     (*init)(const struct kw_device *dev);
    void     (*cs)(const struct kw_device *dev, uint32_t on);           /**<
         * \~english @brief 1 = selects the device on the bus
         * \~korean  @brief 1이면 버스의 장치를 선택한다.
         */
    uint32_t (*xfer)(const struct kw_device *dev, uint32_t tx);         /**<
         * \~english @brief sends the low byte, returns the byte received or KW_SPI_TIMEOUT
         * \~korean  @brief 하위 바이트를 보내고 수신한 바이트 또는 KW_SPI_TIMEOUT을 반환한다.
         */
};

KW_INLINE void kw_spi_init(const struct kw_device *dev)
{
    if (kw_dev_is(dev, KW_CLASS_SPI))
        KW_API(dev, struct kw_spi_ops)->init(dev);
}

KW_INLINE void kw_spi_cs(const struct kw_device *dev, uint32_t on)
{
    if (kw_dev_is(dev, KW_CLASS_SPI))
        KW_API(dev, struct kw_spi_ops)->cs(dev, on);
}

KW_INLINE uint32_t kw_spi_xfer(const struct kw_device *dev, uint32_t tx)
{
    return kw_dev_is(dev, KW_CLASS_SPI) ? KW_API(dev, struct kw_spi_ops)->xfer(dev, tx) : KW_SPI_TIMEOUT;
}
#endif

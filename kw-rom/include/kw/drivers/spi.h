/**
 * @file
 * \~english @brief kw-rom: device class "spi": an SPI controller with one chip select.
 * \~korean  @brief kw-rom의 spi 장치 클래스다.
 *           칩 선택 신호가 하나인 SPI 컨트롤러다.
 */
#ifndef KW_DRIVERS_SPI_H
#define KW_DRIVERS_SPI_H
#include <kw/class.h>

struct kw_spi_ops {
    void     (*init)(const struct kw_device *dev);              /**<
         * \~english @brief mode 0, 8 bits, a clock the reset clock allows
         * \~korean  @brief 모드 0, 8비트로 설정하며 리셋 클록에서 가능한 클록을 쓴다.
         */
    void     (*cs)(const struct kw_device *dev, uint32_t on);   /**<
         * \~english @brief 1 = chip selected
         * \~korean  @brief 1이면 칩이 선택된다.
         */
    uint32_t (*xfer)(const struct kw_device *dev, uint32_t tx);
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
/**
 * \~english @brief One byte out, one byte in: 0..255, or KW_SPI_TIMEOUT when the controller has not finished it after 10 ms.
 *           A controller without a clock reads as 0: a driver must wait for a bit that turns 1. Its loop serves the watchdog.
 * \~korean  @brief 한 바이트씩 보내고 받는다.
 *           0..255를 반환하며 컨트롤러가 10 ms 안에 끝내지 못하면 KW_SPI_TIMEOUT을 반환한다. 클록이 없는 컨트롤러는 0으로
 *           읽히므로 드라이버는 비트가 1이 되기를 기다려야 한다. 루프에서 watchdog을 갱신한다.
 */
#define KW_SPI_TIMEOUT 0xFFFFFFFFu
KW_INLINE uint32_t kw_spi_xfer(const struct kw_device *dev, uint32_t tx)
{
    return kw_dev_is(dev, KW_CLASS_SPI) ? KW_API(dev, struct kw_spi_ops)->xfer(dev, tx) : KW_SPI_TIMEOUT;
}
#endif

/**
 * @file
 * \~english @brief kw-rom: device class "flash": a serial flash that is read byte by byte.
 *           Results: 0 = done, -1 = failed.
 * \~korean  @brief kw-rom의 flash 장치 클래스다.
 *           직렬 플래시를 바이트 단위로 읽는다. 0은 완료, -1은 실패다.
 */
#ifndef KW_DRIVERS_FLASH_H
#define KW_DRIVERS_FLASH_H
#include <kw/class.h>

struct kw_flash_ops {
    int (*init)(const struct kw_device *dev);
    int (*read)(const struct kw_device *dev, uint32_t first, uint32_t blk, uint8_t *dst);
};
/**
 * \~english @brief Wake, reset, then up to 500 ms for "not busy"; -1 at once if the controller of the bus does not finish a byte.
 * \~korean  @brief 깨우고 리셋한 뒤 busy가 풀릴 때까지 최대 500 ms 기다린다.
 *           버스 컨트롤러가 한 바이트 전송을 끝내지 못하면 즉시 -1을 반환한다.
 */
KW_INLINE int kw_flash_init(const struct kw_device *dev)
{
    return kw_dev_is(dev, KW_CLASS_FLASH) ? KW_API(dev, struct kw_flash_ops)->init(dev) : -1;
}
/**
 * \~english @brief Block blk (512 bytes) of the slot that begins at block first.
 *           -1: the controller of the bus stopped, or, without any access, the block does not end before KW_ROM_NOR_CEIL.
 * \~korean  @brief 블록 first에서 시작하는 slot의 블록 blk(512바이트)다.
 *           버스 컨트롤러가 멈추거나 블록이 KW_ROM_NOR_CEIL 전에 끝나지 않으면 -1이다. 후자는 접근하지 않는다.
 */
KW_INLINE int kw_flash_read(const struct kw_device *dev, uint32_t first, uint32_t blk, uint8_t *dst)
{
    return kw_dev_is(dev, KW_CLASS_FLASH) ? KW_API(dev, struct kw_flash_ops)->read(dev, first, blk, dst) : -1;
}
#endif

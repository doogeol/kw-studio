/**
 * @file
 * \~english @brief kw-bl1, class flash: a NOR flash that is read by address.
 *           Results: 0 = done, -1 = failed.
 * \~korean  @brief kw-bl1의 flash 클래스다.
 *           주소로 읽는 NOR 플래시로 0은 완료, -1은 실패다.
 */
#ifndef KW_DRIVERS_FLASH_H
#define KW_DRIVERS_FLASH_H
#include <kw/class.h>

struct kw_flash_ops {
    int  (*init)(const struct kw_device *dev);                          /**<
         * \~english @brief with its bus: wake, reset, up to 500 ms for "not busy"
         * \~korean  @brief 버스와 함께 깨우고 리셋한 뒤 busy가 풀릴 때까지 최대 500 ms 기다린다.
         */
    /**
     * \~english @brief Block blk (512 bytes) of the slot that begins at block first.
     *           -1 without any access: it does not end before KW_BL1_NOR_CEIL.
     * \~korean  @brief 블록 first에서 시작하는 slot의 블록 blk(512바이트)다.
     *           KW_BL1_NOR_CEIL 전에 끝나지 않으면 접근하지 않고 -1을 반환한다.
     */
    int  (*read)(const struct kw_device *dev, uint32_t first, uint32_t blk, uint8_t *dst);
    /**
     * \~english @brief A tried word in the state record of slot 3 or 4, else -1 without any access; bits only clear.
     *           Waits up to 20 ms for the end; the caller reads back.
     * \~korean  @brief slot 3 또는 4의 상태 레코드에 있는 tried 워드만 쓴다.
     *           다른 위치면 접근 없이 -1을 반환한다. 비트는 지울 수만 있다. 완료까지 최대 20 ms 기다리고 호출자가 다시 읽어
     *           확인한다.
     */
    int  (*program)(const struct kw_device *dev, uint32_t off, const uint8_t *src, uint32_t len);
};

KW_INLINE int kw_flash_init(const struct kw_device *dev)
{
    return kw_dev_is(dev, KW_CLASS_FLASH) ? KW_API(dev, struct kw_flash_ops)->init(dev) : -1;
}

KW_INLINE int kw_flash_read(const struct kw_device *dev, uint32_t first, uint32_t blk, uint8_t *dst)
{
    return kw_dev_is(dev, KW_CLASS_FLASH) ? KW_API(dev, struct kw_flash_ops)->read(dev, first, blk, dst) : -1;
}

KW_INLINE int kw_flash_program(const struct kw_device *dev, uint32_t off, const uint8_t *src, uint32_t len)
{
    return kw_dev_is(dev, KW_CLASS_FLASH) ? KW_API(dev, struct kw_flash_ops)->program(dev, off, src, len) : -1;
}
#endif

/* Driver ramdev ("kw,ramdisk"): a RAM disk as a device of class "block".
 * ramdev 드라이버("kw,ramdisk"). RAM 디스크를 "block" 클래스 장치로 제공한다. */
#ifndef DRV_RAMDEV_H
#define DRV_RAMDEV_H

#include <stdint.h>
#include <kw/kw_config.h>

#define RAMDEV_BLOCK 512u                   /* bytes of a block: that of an eMMC, so code can be tried without one
                                             * 블록의 바이트 수. eMMC 없이도 코드를 시험하도록 eMMC와 맞춘다. */

/* The memory of one device: zero at reset, and nothing of it is kept over a reset. Aligned for a fast memcpy().
 * 장치 하나의 메모리다. 리셋하면 0으로 초기화되며 이전 내용은 남지 않는다. memcpy()가 빠르게 동작하도록 정렬한다. */
struct ramdev_data {
    _Alignas(4) uint8_t mem[KW_CFG_RAMDISK_BYTES];
};

#endif /* DRV_RAMDEV_H / DRV_RAMDEV_H 헤더 가드 */

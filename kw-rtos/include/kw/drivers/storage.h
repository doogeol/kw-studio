/**
 * @file
 * \~english @brief kw-rtos: what the storage classes (flash, block, mmc) have in common: the description of a storage device.
 *
 *           There is no table of operations that all of them share. kw_flash_geometry(), kw_block_geometry() and
 *           kw_part_geometry() fill in the structure below; the partition layer (kw/storage.h) branches on the class of the
 *           device and calls the functions of that class.
 * \~korean  @brief kw-rtos의 저장 장치 클래스(flash, block, mmc)가 공유하는 장치 정보다.
 *           세 클래스 모두에 공통인 연산 표는 없다. kw_flash_geometry(), kw_block_geometry(), kw_part_geometry()가 아래 구조체를
 *           채운다. 파티션 계층(kw/storage.h)은 장치 클래스에 따라 분기해 해당 클래스의 함수를 호출한다.
 */
#ifndef KW_DRIVERS_STORAGE_H
#define KW_DRIVERS_STORAGE_H

#include <stdint.h>

/**
 * \~english @brief Size and rules of a storage device, or of a partition on it.
 *           Constant while the device is ready.
 * \~korean  @brief 저장 장치 또는 그 안의 파티션의 크기와 규칙.
 *           장치가 준비된 동안에는 일정하다.
 */
struct kw_storage_geometry {
    uint32_t unit;                  /**<
         * \~english @brief bytes in an addressable unit: 1 (flash), 512 (eMMC, RAM disk)
         * \~korean  @brief 주소 지정 단위당 바이트 수.
         *           플래시는 1, eMMC와 RAM 디스크는 512
         */
    uint32_t count;                 /**<
         * \~english @brief number of units
         * \~korean  @brief 단위 개수
         */
    uint32_t erase_units;           /**<
         * \~english @brief units in an erase block; 0: nothing needs erasing, a write replaces the data
         * \~korean  @brief 지우기 블록당 단위 수.
         *           0이면 지울 필요 없이 쓰기로 데이터를 교체한다.
         */
    uint32_t flags;                 /**<
         * \~english @brief KW_STORAGE_F_*
         * \~korean  @brief KW_STORAGE_F_* 플래그
         */
};

/**
 * \~english @brief kw_storage_geometry.flags: neither writing nor erasing is possible.
 * \~korean  @brief kw_storage_geometry.flags에서 쓰기와 지우기가 모두 불가능하다는 뜻이다.
 */
#define KW_STORAGE_F_READ_ONLY 0x01u
/**
 * \~english @brief kw_storage_geometry.flags: a write without an erase before it leaves old AND new (NOR flash).
 * \~korean  @brief kw_storage_geometry.flags에서 먼저 지우지 않고 쓰면 기존 값과 새 값의 AND가 남는다는 뜻이다(NOR 플래시).
 */
#define KW_STORAGE_F_AND_WRITE 0x02u

#endif /* KW_DRIVERS_STORAGE_H / KW_DRIVERS_STORAGE_H 헤더 가드 */

/**
 * @file
 * \~english @brief kw-rtos: fixed partitions of storage devices, generated from the "fixed-partitions" nodes of the devicetree.
 * \~korean  @brief kw-rtos에서 devicetree의 "fixed-partitions" 노드로부터 생성한 저장 장치의 고정 파티션이다.
 */
#ifndef KW_PARTITION_H
#define KW_PARTITION_H

#include <stdint.h>

/**
 * \~english @brief One partition, an element of the generated table kw_partitions[]: 12 bytes.
 * \~korean  @brief 파티션 하나는 생성된 kw_partitions[] 테이블의 원소로 12바이트다.
 */
struct kw_partition {
    uint32_t start;         /**<
         * \~english @brief first unit: bytes on NOR flash, 512-byte blocks on eMMC
         * \~korean  @brief 첫 단위의 위치다.
         *           NOR 플래시는 바이트, eMMC는 512바이트 블록으로 센다.
         */
    uint32_t count;         /**<
         * \~english @brief number of units
         * \~korean  @brief 단위 개수
         */
    uint8_t  storage;       /**<
         * \~english @brief enum kw_dt_storage: index into kw_storage[]
         * \~korean  @brief enum kw_dt_storage 값으로 kw_storage[]의 인덱스다.
         */
    uint8_t  hw_part;       /**<
         * \~english @brief eMMC: 0 user area, 1 boot area 1, 2 boot area 2.
         *           Others: 0
         * \~korean  @brief eMMC에서 0은 사용자 영역, 1은 부트 영역 1, 2는 부트 영역 2다.
         *           다른 장치는 0이다.
         */
    uint8_t  flags;         /**<
         * \~english @brief KW_PART_*
         * \~korean  @brief KW_PART_* 플래그
         */
    uint8_t  index;         /**<
         * \~english @brief kw,index of the devicetree: the number by which other images know the partition
         * \~korean  @brief devicetree의 kw,index로 다른 이미지가 이 파티션을 식별하는 번호다.
         */
};
/**
 * \~english @brief Bits of kw_partition.flags.
 * \~korean  @brief kw_partition.flags의 비트
 */
#define KW_PART_RO      0x01u   /**<
     * \~english @brief "read-only" in the devicetree: writes and erases are refused
     * \~korean  @brief devicetree에서 "read-only"로 지정하면 쓰기와 지우기를 거부한다.
     */
#define KW_PART_GUARDED 0x02u   /**<
     * \~english @brief closed for writing until kw_guard_open(), kw/guard.h: a boot slot (index 1 to 4), or "kw,guarded" or
     *           "read-only" in the devicetree; the last one cannot be opened
     * \~korean  @brief kw_guard_open() 전까지 쓰기를 막는다(kw/guard.h).
     *           부팅 slot(인덱스 1~4), devicetree의 "kw,guarded" 또는 "read-only"가 해당한다. 마지막은 열 수 없다.
     */

/**
 * \~english @brief One area that is closed for writing, an element of the generated table kw_guards[]: 12 bytes.
 *           Its index is KW_GUARD_ID_<LABEL> for a partition and KW_GUARD_ID_<HOST>_BOOT1 and _BOOT2 for the boot areas of an
 *           eMMC. The rows of the partitions come first.
 * \~korean  @brief 쓰기 차단 영역 하나는 생성된 kw_guards[] 테이블의 원소로 12바이트다.
 *           인덱스는 파티션이면 KW_GUARD_ID_<LABEL>, eMMC 부트 영역이면 KW_GUARD_ID_<HOST>_BOOT1과 _BOOT2다. 파티션 행이 먼저
 *           온다.
 */
struct kw_guard_area {
    uint32_t start, count;  /**<
         * \~english @brief units of the device
         * \~korean  @brief 장치의 단위
         */
    uint8_t  dev;           /**<
         * \~english @brief index into kw_devices[]
         * \~korean  @brief kw_devices[] 인덱스
         */
    uint8_t  area;          /**<
         * \~english @brief as kw_partition.hw_part
         * \~korean  @brief kw_partition.hw_part와 같다.
         */
    uint8_t  flags;         /**<
         * \~english @brief KW_GUARD_F_*
         * \~korean  @brief KW_GUARD_F_* 플래그
         */
    uint8_t  slot;          /**<
         * \~english @brief 1 to 4: this boot slot; 0: none
         * \~korean  @brief 1~4는 해당 부팅 slot, 0은 없음
         */
};
#define KW_GUARD_F_RO       0x01u   /**<
     * \~english @brief cannot be opened
     * \~korean  @brief 열 수 없다.
     */
#define KW_GUARD_F_WHOLE    0x02u   /**<
     * \~english @brief a boot area from its first to its last block
     * \~korean  @brief 첫 블록부터 마지막 블록까지 부트 영역 전체
     */

#endif /* KW_PARTITION_H / KW_PARTITION_H 끝 */

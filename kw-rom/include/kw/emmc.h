/** @file Read-only eMMC protocol. The controller interface is in kw/drivers/mmc.h. */
#ifndef KW_EMMC_H
#define KW_EMMC_H
#include <kw/device.h>

/**
 * \~english @brief Only subsys/emmc/mmc_core.c calls the four host operations in kw/drivers/mmc.h.
 * \~korean  @brief 호스트에 연결된 eMMC 장치다.
 *           kw/drivers/mmc.h의 호스트 연산 네 개는 subsys/emmc/mmc_core.c에서만 호출한다.
 */
/**
 * \~english @brief Host reset, supply ramp, CMD0, CMD1 (about 1 s at most), CMD2, CMD3, CMD7, transfer clock.
 *           Nothing protects the answer "byte addressing": such a device has to refuse a CMD17 at KW_ROM_LBA_ODD, and all of it
 *           is done a second time. Overwrites rom_blk.
 * \~korean  @brief 호스트 리셋, 전원 상승, CMD0, CMD1(최대 약 1 s), CMD2, CMD3, CMD7, 전송 클록 순이다.
 *           ‘바이트 주소 지정’ 응답에는 보호 장치가 없다. 이런 장치는 KW_ROM_LBA_ODD에서 CMD17을 거부해야 하며 전체 절차를 한 번
 *           더 수행한다. rom_blk를 덮어쓴다.
 */
int  kw_mmc_init(const struct kw_device *dev);
/**
 * \~english @brief Block blk of the slot that begins at block first of area 0 (user area), 1 or 2 (boot area): selects the area
 *           when it changes (CMD6 + CMD13), then CMD17; before a block whose number is a multiple of 512, one more CMD17
 *           for the second block behind it.
 *           After any error once more from a new kw_mmc_init(). Another area, first outside of the slots (KW_ROM_LBA_FLOOR,
 *           KW_ROM_LBA_CEIL), or a block behind their end: -1, and nothing is sent.
 * \~korean  @brief area 0(사용자 영역), 1 또는 2(부팅 영역)의 블록 first에서 시작하는 slot의 블록 blk를 읽는다.
 *           영역이 바뀌면 CMD6 + CMD13으로 영역을 선택한다. 읽기에는 CMD17을 쓴다. 블록 번호가 512의 배수면 CMD17을 한 번 더 보내
 *           두 블록 뒤를 먼저 읽는다. 오류가 나면 kw_mmc_init()부터 한 번 더 시도한다. 다른 area를 지정하거나 first가 slot
 *           범위(KW_ROM_LBA_FLOOR, KW_ROM_LBA_CEIL)를 벗어나거나 블록이 범위 끝을 넘으면 아무것도 보내지 않고 -1을 반환한다.
 */
int  kw_mmc_read(const struct kw_device *dev, uint32_t area, uint32_t first, uint32_t blk, uint8_t *dst);
int  kw_mmc_known(void);                                /**<
     * \~english @brief 1 = a device was identified, so its host has a clock
     * \~korean  @brief 1이면 장치 식별을 마쳤으므로 호스트에 클록이 공급된다.
     */
void kw_mmc_done(const struct kw_device *dev);          /**<
     * \~english @brief CMD0: device idle, user area selected
     * \~korean  @brief CMD0로 장치를 유휴 상태에 두고 사용자 영역을 선택한다.
     */
#endif

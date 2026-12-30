/**
 * @file
 * \~english @brief Polled eMMC protocol and the bounds of the firmware layout.
 * \~korean  @brief 폴링 방식의 eMMC 프로토콜과 펌웨어 영역 경계를 다룬다.
 */
#ifndef KW_EMMC_H
#define KW_EMMC_H
#include <kw/device.h>

/**
 * \~english @brief The eMMC device.
 *           area = 0 user area, 1 or 2 boot area; selected when it changes (CMD6 + CMD13).
 * \~korean  @brief eMMC 장치다.
 *           area가 0이면 사용자 영역, 1 또는 2이면 부트 영역이다. 영역이 바뀔 때 선택한다(CMD6 + CMD13).
 */
/**
 * \~english @brief Host reset, CMD0, CMD1 (about 1 s at most), CMD2, CMD3, CMD7, transfer clock.
 *           Nothing protects the answer "byte addresses": such a device has to refuse a CMD17 at KW_BL1_LBA_ODD, and all of it is
 *           done a second time. Overwrites bl1_blk.
 * \~korean  @brief 호스트 리셋, CMD0, CMD1(최대 약 1 s), CMD2, CMD3, CMD7, 전송 클록 순이다.
 *           ‘바이트 주소’ 응답에는 보호 장치가 없다. 이런 장치는 KW_BL1_LBA_ODD에서 CMD17을 거부해야 하며 전체 절차를 한 번 더
 *           수행한다. bl1_blk를 덮어쓴다.
 */
int  kw_mmc_init(const struct kw_device *dev);
/**
 * \~english @brief Block blk of the slot that begins at block first; retried once from reset.
 *           Before a block whose number is a multiple of 512 the one behind it is read, too. Another area, first outside of the
 *           slots (KW_BL1_LBA_FLOOR, KW_BL1_LBA_CEIL), or a block behind their end: -1, and nothing is sent.
 * \~korean  @brief 블록 first에서 시작하는 slot의 블록 blk를 읽는다.
 *           리셋부터 한 번 재시도한다. 블록 번호가 512의 배수이면 그다음 블록도 먼저 읽는다. 다른 영역이거나 first가 slot
 *           범위(KW_BL1_LBA_FLOOR, KW_BL1_LBA_CEIL) 밖이거나 블록이 끝을 넘으면 아무것도 보내지 않고 -1을 반환한다.
 */
int  kw_mmc_read(const struct kw_device *dev, uint32_t area, uint32_t first, uint32_t blk, uint8_t *dst);
/**
 * \~english @brief Sets the 4 bytes at off of the state record at block lba to those at rec + off.
 *           Everything else that is written comes from the device: the block is read again into rec just before. CMD23 (reliable)
 *           + CMD25, or CMD24; then CMD13. Never repeated; after an error the device is started again from reset, because a
 *           refused block can leave it in the receive state. Another block than the state records of slot 3 and 4, or an off that
 *           is no tried word: -1, and nothing is sent.
 * \~korean  @brief 블록 lba의 상태 레코드에서 off 위치의 4바이트를 rec + off의 값으로 바꾼다.
 *           직전에 블록을 rec로 다시 읽으므로 나머지는 장치에서 읽은 값 그대로 쓴다. CMD23(reliable) + CMD25 또는 CMD24 후
 *           CMD13을 보낸다. 재시도하지 않는다. 장치가 블록을 거부하면 수신 상태에 머물 수 있어 오류 후 리셋부터 다시 시작한다.
 *           slot 3, 4의 상태 레코드가 아닌 블록이거나 off가 tried 워드가 아니면 아무것도 보내지 않고 -1을 반환한다.
 */
int  kw_mmc_write(const struct kw_device *dev, uint32_t area, uint32_t lba, uint8_t *rec, uint32_t off);
int  kw_mmc_known(void);                            /**<
     * \~english @brief 1 while the selected card has a verified configuration
     * \~korean  @brief 선택한 카드의 설정이 유효할 때 1이다.
     */
void kw_mmc_done(const struct kw_device *dev);      /**<
     * \~english @brief Invalidate the cached state and send CMD0 to idle the device
     * \~korean  @brief 저장한 상태를 무효화하고 CMD0로 장치를 유휴 상태로 둔다.
     */
#endif

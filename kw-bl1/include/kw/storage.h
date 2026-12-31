/**
 * @file
 * \~english @brief Firmware slots, trial records and the selected medium.
 * \~korean  @brief 펌웨어 슬롯과 시험 기록, 열린 매체를 관리한다.
 */
#ifndef KW_STORAGE_H
#define KW_STORAGE_H
#include <stdint.h>
struct kw_img_hdr;

uint32_t medium_cur(void);              /**<
     * \~english @brief open medium (KW_MEDIUM_*), or zero if closed, failed or inconsistent
     * \~korean  @brief 현재 열린 매체(KW_MEDIUM_*)다.
     *           닫혔거나 열기에 실패했거나 두 사본이 다르면 0이다.
     */
int  medium_open(uint32_t medium);      /**<
     * \~english @brief KW_MEDIUM_*: start it from reset, whatever the ROM left; -1 absent or not built in
     * \~korean  @brief KW_MEDIUM_* 매체를 ROM이 남긴 상태와 관계없이 리셋부터 시작한다.
     *           매체가 없거나 빌드에 빠졌으면 -1이다.
     */
/**
 * \~english @brief n blocks from block blk of slot 3 / 4 (0 = stream); -1 without any access for another slot or a block outside
 *           of it.
 * \~korean  @brief slot 3 또는 4의 블록 blk부터 n개 블록을 읽는다(0은 스트림).
 *           다른 slot이거나 범위 밖 블록이면 접근하지 않고 -1을 반환한다.
 */
int  medium_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst);
/**
 * \~english @brief Stores the 4 bytes at offset off of bl1_blk in the state block, block 1 of the slot: NOR programs them (bits
 *           only clear), eMMC reads the block again, changes them and writes it.
 *           The caller reads back. -1 without any access when off is not the place of a tried word or the slot is not 3 or 4: BL1
 *           writes nothing else (contract 4.2).
 * \~korean  @brief bl1_blk의 오프셋 off에 있는 4바이트를 slot의 블록 1인 상태 블록에 저장한다.
 *           NOR는 해당 바이트를 프로그램하고 비트는 지울 수만 있다. eMMC는 블록을 다시 읽고 수정해 쓴다. 호출자가 다시 읽어
 *           확인한다. off가 tried 워드 위치가 아니거나 slot이 3 또는 4가 아니면 접근 없이 -1을 반환한다. BL1은 그 밖에는 아무것도
 *           쓰지 않는다(계약 4.2).
 */
int  medium_mark(uint32_t slot, uint32_t off);
/**
 * \~english @brief 1: this NOR shows the header h of the slot a second time, half of the slots further on, so it is smaller than
 *           they are; or it could not be asked.
 *           0: not so, and every medium that is no NOR. Overwrites bl1_blk.
 * \~korean  @brief NOR에서 전체 slot 영역의 절반만큼 뒤에 slot 헤더 h가 다시 보이면 NOR가 slot 영역보다 작으므로 1이다.
 *           확인할 수 없어도 1이다. 그 밖의 경우와 NOR가 아닌 매체는 0이다. bl1_blk를 덮어쓴다.
 */
int  medium_repeats(uint32_t slot, const struct kw_img_hdr *h);
/* Read the NOR alias probe for a product image into bl1_blk.
 * -1: failure, 0: other medium, 1: block available. */
int  medium_read_partner(uint32_t slot);
uint32_t medium_close(void);            /**<
     * \~english @brief Close without acknowledging a stream. Idle the card and return the medium for handoff.
     * \~korean  @brief 스트림에 응답하지 않고 매체를 닫는다. 카드를 유휴 상태로 두고 인계할 매체 번호를 반환한다.
     */
#endif

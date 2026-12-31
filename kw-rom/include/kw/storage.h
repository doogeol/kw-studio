/** @file Read-only boot slots shared by the image checks and boot policy. */
#ifndef KW_STORAGE_H
#define KW_STORAGE_H
#include <stdint.h>
struct kw_img_hdr;

/**
 * \~english @brief Medium layer (rom_medium.c).
 * \~korean  @brief 매체 계층(rom_medium.c).
 */
int  medium_open(uint32_t medium);      /**<
     * \~english @brief KW_MEDIUM_*: start it from reset; -1 absent, dead or not built in
     * \~korean  @brief KW_MEDIUM_* 매체를 리셋부터 시작한다.
     *           없거나 응답하지 않거나 빌드에 빠졌으면 -1이다.
     */
/**
 * \~english @brief Reads n blocks of 512 bytes from block blk of a slot (1..4; 0 = the stream) to dst (word aligned).
 *           blk counts from the first block of the slot. The stream reads forward only. -1 without any access when a block lies
 *           outside of the slot.
 * \~korean  @brief slot(1..4, 0은 스트림)의 블록 blk부터 512바이트 블록 n개를 워드 경계에 맞춘 dst로 읽는다.
 *           blk는 slot의 첫 블록부터 센다. 스트림은 앞으로만 읽는다. 블록이 slot 범위를 벗어나면 접근 없이 -1을 반환한다.
 */
int  medium_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst);
/**
 * \~english @brief 1: this NOR shows the header h of the slot a second time, half of the slots further on, so it is smaller than
 *           they are; or it could not be asked.
 *           0: not so, and every medium that is no NOR. Overwrites rom_blk.
 * \~korean  @brief NOR에서 전체 slot 영역의 절반만큼 뒤에 slot 헤더 h가 다시 보이면 NOR가 slot 영역보다 작으므로 1이다.
 *           확인할 수 없어도 1이다. 그 밖의 경우와 NOR가 아닌 매체는 0이다. rom_blk를 덮어쓴다.
 */
int  medium_repeats(uint32_t slot, const struct kw_img_hdr *h);
#ifdef board_boot_policy
/** 1 = NOR partner block in rom_blk, 0 = other medium, -1 = read failed. */
int medium_read_partner(uint32_t slot);
#endif
void medium_close(void);                /**<
     * \~english @brief before the jump: eMMC CMD0; stream: sends 'K' and lets it leave the line
     * \~korean  @brief 점프 전에 eMMC에는 CMD0을 보내고 스트림에는 'K'를 보낸 뒤 회선으로 나갈 때까지 기다린다.
     */
#endif

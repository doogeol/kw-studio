/**
 * @file
 * \~english @brief Block protocol of the recovery UART.
 * \~korean  @brief 복구 UART의 블록 전송 규약이다.
 */
#ifndef KW_STREAM_H
#define KW_STREAM_H
#include <stdint.h>

/**
 * \~english @brief Own recovery stream (subsys/stream/stream.c, only with KW_DT_BOOT_STREAM) on the UART that the board calls
 *           kw,recovery-uart.
 * \~korean  @brief 보드가 kw,recovery-uart로 지정한 UART의 자체 복구 스트림이다(subsys/stream/stream.c, KW_DT_BOOT_STREAM을 쓸
 *           때만).
 */
void stream_open(void);                 /**<
     * \~english @brief UART on
     * \~korean  @brief UART를 켠다.
     */
int  stream_read(uint32_t blk, uint8_t *dst);   /**<
     * \~english @brief block blk, asked for with '?'
     * \~korean  @brief '?'로 요청한 블록 blk
     */
/** \~english @brief Send K on success, E and the reason on failure. Drain the UART before handoff.
 *  \~korean  @brief 성공 시 K, 실패 시 E와 사유를 보낸 뒤 인계하기 전에 전송을 마친다. */
void stream_reply(int accepted, uint32_t reason);
#endif

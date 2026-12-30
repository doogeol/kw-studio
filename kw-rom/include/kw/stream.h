/** @file Recovery transport. The reply completes before reinitialisation or hand-off. */
#ifndef KW_STREAM_H
#define KW_STREAM_H
#include <stdint.h>

/**
 * \~english @brief Recovery stream (stream.c) on the UART that the board names as KW_DEV_RECOVERY_UART.
 * \~korean  @brief 보드가 KW_DEV_RECOVERY_UART로 지정한 UART의 복구 스트림(stream.c)이다.
 */
void stream_open(void);                 /**<
     * \~english @brief UART on
     * \~korean  @brief UART를 켠다.
     */
/**
 * \~english @brief Block blk of the stream, asked for with '?'; blocks before it are received and dropped.
 * \~korean  @brief '?'로 요청한 스트림의 블록 blk다.
 *           앞선 블록은 받아서 버린다.
 */
int  stream_read(uint32_t blk, uint8_t *dst);
/* Acknowledge a successful transfer with K or send E and the reason for rejection.
 * 성공 시 K, 거절 시 E와 거절 코드를 전송한다. */
void stream_reply(int accepted, uint32_t reason);
#endif

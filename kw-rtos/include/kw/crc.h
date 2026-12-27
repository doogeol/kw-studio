/**
 * @file
 * \~english @brief kw-rtos: CRC-32 as computed by zlib.
 *           Component crc; it needs neither kernel nor chip.
 * \~korean  @brief kw-rtos의 zlib 방식 CRC-32다.
 *           crc 컴포넌트는 커널이나 칩이 필요 없다.
 */
#ifndef KW_CRC_H
#define KW_CRC_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief CRC-32 (reflected polynomial 0xEDB88320) of `len` bytes at `data`.
 *             crc    0 for the first piece, the result of the piece before for every further one
 *             data   any alignment; not read if len is 0
 *           len    bytes Returns what zlib.crc32(data, crc) returns. The CRC of data that is followed by its own CRC, stored
 *                  little endian, is 0x2144DF1C. Works bit by bit, without a table: small, not fast. Any context: thread,
 *                  interrupt, boot.
 * \~korean  @brief `data`부터 `len`바이트의 CRC-32(반사 다항식 0xEDB88320)를 구한다.
 *           crc는 첫 조각이면 0, 이후에는 직전 조각의 결과다. data는 정렬 제약이 없고 len이 0이면 읽지 않는다. len의 단위는
 *           바이트다. zlib.crc32(data, crc)와 같은 값을 반환한다. 데이터 뒤에 그 CRC를 리틀 엔디언으로 붙여 다시 CRC를 계산하면
 *           0x2144DF1C다. 표 없이 비트 단위로 처리해 작지만 느리다. 스레드, 인터럽트, 부팅 등 모든 문맥에서 쓴다.
 */
uint32_t kw_crc32(uint32_t crc, const void *data, uint32_t len);

#ifdef __cplusplus
}
#endif
#endif /* KW_CRC_H / KW_CRC_H 끝 */

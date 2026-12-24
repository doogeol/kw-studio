/* kw-rtos: CRC-32 as computed by zlib. Component crc; it needs neither kernel nor chip. */
#ifndef KW_CRC_H
#define KW_CRC_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* CRC-32 (reflected polynomial 0xEDB88320) of `len` bytes at `data`.
 *   crc    0 for the first piece, the result of the piece before for every further one
 *   data   any alignment; not read if len is 0
 *   len    bytes
 * Returns what zlib.crc32(data, crc) returns. The CRC of data that is followed by its own CRC, stored
 * little endian, is 0x2144DF1C. Works bit by bit, without a table: small, not fast. Any context: thread,
 * interrupt, boot. */
uint32_t kw_crc32(uint32_t crc, const void *data, uint32_t len);

#ifdef __cplusplus
}
#endif
#endif /* KW_CRC_H */

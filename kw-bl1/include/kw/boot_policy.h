/** Board-owned firmware formats and selection. No structure below is an on-flash ABI. */
#ifndef KW_BOOT_POLICY_H
#define KW_BOOT_POLICY_H
#include <kw/bl1.h>

#if defined(board_boot_policy) || defined(KW_BOARD_HAS_MAIN)
/* Only the loaded firmware's properties cross this boundary. The product
 * defines its own headers, metadata, state encoding and validation.
 * 제품이 원본 헤더와 상태를 검증하고 실행에 필요한 값만 채운다. */
struct kw_boot_image {
    uint32_t payload_offset;  /* nonzero byte offset in slot, no alignment requirement */
    uint32_t payload_size, load_addr, entry, payload_crc;
    uint32_t version, rollback, min_bl1;
    uint16_t chip, board, min_rom, sig_size;  /* signature follows payload without padding */
    uint8_t cpu, confirmed;
};

/* first is borrowed until the next storage read. Output starts zeroed.
 * Return 0 after validating the original header, or a header rejection (0x10..0x1B). */
typedef uint32_t (*kw_boot_decode_fn)(uint32_t slot, const uint8_t first[512], struct kw_boot_image *out);

/* Storage only, slots 3/4. The destination is caller-owned and separate from bl1_blk. */
int bl1_read_bytes(uint32_t slot, uint32_t offset, void *dst, uint32_t length);
void bl1_boot_default(void);  /* standard KIMG pair, including trial accounting */
uint32_t bl1_try_slot(uint32_t slot);  /* a single standard KIMG */
uint32_t bl1_try_custom(uint32_t slot, kw_boot_decode_fn decode);  /* no trial writes */
#endif
#endif

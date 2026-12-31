/** @file Optional board policy for an open storage medium. See doc/custom-boot.ko.md. */
#ifndef KW_BOOT_POLICY_H
#define KW_BOOT_POLICY_H
#include <kw/rom.h>

/* In RAM only. The board owns the bytes in flash, including their integrity check.
 * RAM에서만 사용하는 전달 값이다. 플래시의 실제 구조와 그 검증은 보드가 정의한다. */
struct kw_boot_image {
    uint32_t payload_block;     /* first 512-byte block relative to the slot, >= 1 */
    uint32_t payload_size, load_addr, entry, payload_crc;
    uint32_t version, rollback, min_bl1;
    uint16_t chip, board, min_rom, sig_size;
    uint8_t type, cpu, confirmed;
};

/* The first block is borrowed until the next read. Verify the original header before
 * returning 0. Return 0x10..0x1B on failure. Unassigned output fields start at 0.
 * 첫 블록은 다음 읽기 전까지만 유효하다. 원본 헤더 검증 후 성공은 0, 실패는 거부 코드다. */
typedef uint32_t (*kw_boot_decode_fn)(uint32_t slot, const uint8_t first[512], struct kw_boot_image *out);

#ifdef board_boot_policy
/* All attempts return only on failure. The caller never needs to close the medium.
 * 성공하면 돌아오지 않는다. 매체를 닫는 책임은 ROM에 있다. */
void rom_boot_default(void);           /* fresh contract 4.1 scan, clears rejects */
uint32_t rom_try_slot(uint32_t slot);  /* one KIMG, including unconfirmed */
uint32_t rom_try_custom(uint32_t slot, kw_boot_decode_fn decode);
#endif
#endif

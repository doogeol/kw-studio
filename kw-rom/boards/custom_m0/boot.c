/* Example of a legacy product port on the NOR-only reference board.
 * 예시 보드에서만 제품 전용 헤더와 부팅 순서를 사용한다. */
#include <kw/boot_policy.h>
#include "product.h"

_Static_assert(sizeof(struct product_header) == 40 && offsetof(struct product_header, header_crc) == 36,
               "PRD1 wire layout");

static uint32_t product_decode(uint32_t slot, const uint8_t first[512], struct kw_boot_image *out)
{
    struct product_header h;
    (void)slot;
    memcpy(&h, first, sizeof(h));
    if (h.magic != PRODUCT_MAGIC)
        return KW_RJ_MAGIC;
    if (kw_crc32(first, offsetof(struct product_header, header_crc)) != h.header_crc)
        return KW_RJ_HDR_CRC;
    if (h.product != PRODUCT_ID)
        return KW_RJ_IDENT;
    if (h.flags != PRODUCT_OK)
        return KW_RJ_FLAGS;

    out->type = KW_IMG_TYPE_FW;
    out->cpu = 1;                     /* this product only ships Cortex-M0 firmware */
    out->chip = h.chip;
    out->version = h.version;
    out->payload_block = h.payload_block;
    out->payload_size = h.size;
    out->load_addr = h.load;
    out->entry = h.vectors;
    out->payload_crc = h.checksum;
    out->confirmed = 1;
    return 0;
}

void product_boot(uint32_t medium)
{
#ifndef PRODUCT_FW_ONLY
    /* Allow a one-shot BL1 selection without changing either flash image.
     * BL1 슬롯이 명시된 이번 부팅에만 해당 BL1을 먼저 시도한다. */
    uint32_t requested = rom_req & 3u;
    if (requested == 1u || requested == 2u)
        rom_boot_pair(KW_IMG_TYPE_BL1, 1, 2, requested, 3);  /* inspect both, run only the requested one */

#endif
    /* A recognized PRD1 takes priority over firmware hints. Unknown magic selects
     * the standard scan. Read failure or bad PRD1 data selects the factory slot.
     * PRD1은 펌웨어 슬롯 요청보다 우선한다. 매직 불일치 시에는 표준 탐색으로 돌아간다.
     * 읽기 오류나 PRD1 검증 실패 시에는 공장 이미지 다음에 ROM 복구로 넘긴다. */
    if (medium == KW_MEDIUM_NOR && rom_try_custom(4, product_decode) != KW_RJ_MAGIC) {
        rom_try_slot(3);
        return;
    }
#ifdef PRODUCT_FW_ONLY
    /* An unknown record may be a standard firmware. Never search the BL1 pair. */
    uint32_t want = (rom_req >> 2) & 3u;
    rom_boot_pair(KW_IMG_TYPE_FW, 3, 2, want ? want + 2u : 0u, 1);
#else
    rom_boot_default();
#endif
}

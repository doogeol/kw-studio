/* Product-specific record and fallback policy. Firmware slot 4 carries PRD1
 * and slot 3 carries a factory KIMG. Neither format is a requirement of main.c. */
#include <kw/boot_policy.h>
#include "product.h"

_Static_assert(sizeof(struct product_header) == 40 && offsetof(struct product_header, header_crc) == 36,
               "PRD1 wire layout");

static uint32_t decode_product(uint32_t slot, const uint8_t first[512], struct kw_boot_image *out)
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
    if (!h.payload_block || h.payload_block >= (KW_SLOT_FW >> 9))
        return KW_RJ_RANGE;

    out->cpu = 1;  /* Cortex-M0 */
    out->chip = h.chip;
    out->version = h.version;
    out->payload_offset = h.payload_block << 9;
    out->payload_size = h.size;
    out->load_addr = h.load;
    out->entry = h.vectors;
    out->payload_crc = h.checksum;
    out->confirmed = 1;
    return 0;
}

void product_boot(uint32_t medium)
{
    if (medium == KW_MEDIUM_NOR && bl1_try_custom(4, decode_product) != KW_RJ_MAGIC) {
        bl1_try_slot(3);
        return;
    }
    bl1_boot_default();
}

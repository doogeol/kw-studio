/* Product policies reuse the existing driver handles and one block buffer.
 * 제품 정책도 기존 장치 핸들과 블록 버퍼 하나를 사용한다. */
#include <kw/boot_policy.h>

#if defined(board_boot_policy) || defined(KW_BOARD_HAS_MAIN)
#include "bl1_internal.h"

uint32_t bl1_try_slot(uint32_t slot)
{
    if (!SHARE || slot - 3u >= 2u)
        return KW_RJ_RANGE;
    return bl1_boot_pair(slot, 1);
}

void bl1_boot_default(void)
{
    if (SHARE) {
        SHARE->reject[2] = SHARE->reject[3] = KW_RJ_NONE;
        bl1_boot_pair(3, 2);
    }
}

int bl1_read_bytes(uint32_t slot, uint32_t offset, void *dst, uint32_t length)
{
    uint8_t *p = dst;
    if (slot - 3u >= 2u || !span_ok(offset, length, KW_SLOT_FW) || (length && !dst))
        return -1;
    if (!((offset | length) & 511u) && !((uintptr_t)p & 3u))
        return medium_read(slot, offset >> 9, length >> 9, p);
    while (length) {
        uint32_t skip = offset & 511u, n = 512u - skip;
        if (n > length)
            n = length;
        if (medium_read(slot, offset >> 9, 1, bl1_blk))
            return -1;
        memcpy(p, bl1_blk + skip, n);
        length -= n;
        offset += n;
        p += n;
    }
    return 0;
}

/* The checked loader supplies the bounded destination and byte count.
 * KIMG keeps its aligned sectors, including when received by UART. */
uint32_t bl1_fetch(uint32_t slot, const struct kw_img_hdr *h, uint32_t offset, uint8_t *p, uint32_t total)
{
    if (offset) {
        if (bl1_read_bytes(slot, offset, p, total))
            return KW_RJ_READ_PAYLOAD;
    } else if (medium_read(slot, 8, total >> 9, p)) {
        return KW_RJ_READ_PAYLOAD;
    }
    return verify_payload(h, p, offset ? h->payload_size : RND(h->payload_size));
}

static void clear_bytes(void *p, size_t n)
{
    uint8_t *b = p;
    while (n--)
        *b++ = 0;
}

/* FNV-1a is only a conservative NOR alias probe, independent of the wire
 * format. A CRC over records ending in their CRC can have a fixed residue.
 * NOR 반복 주소 판정용이다. 헤더와 자체 CRC를 합친 CRC는 값이 같을 수 있다. */
static uint32_t block_tag(void)
{
    uint32_t i, tag = 2166136261u;
    for (i = 0; i < sizeof(bl1_blk); i++)
        tag = (tag ^ bl1_blk[i]) * 16777619u;
    return tag;
}

static uint32_t attempt(uint32_t slot, kw_boot_decode_fn decode)
{
    struct cand c;
    struct kw_img_hdr *h = &c.h;
    struct kw_boot_image image;
    uint32_t r, tag;
    int probe;
    if (medium_read(slot, 0, 1, bl1_blk))
        return KW_RJ_READ_HDR;
    tag = block_tag();
    clear_bytes(&image, sizeof(image));
    r = decode(slot, bl1_blk, &image);
    if (r)
        return r >= KW_RJ_READ_HDR && r <= KW_RJ_ROLLBACK ? r : KW_RJ_FLAGS;
    if (!image.payload_offset || image.confirmed > 1u)
        return KW_RJ_RANGE;
    probe = medium_read_partner(slot);
    if (probe < 0 || (probe && tag == block_tag()))
        return KW_RJ_READ_HDR;

    /* Only the properties used by the loader, not a fabricated KIMG header.
     * 원본을 검증한 뒤 실행에 필요한 속성만 옮긴다. */
    clear_bytes(h, sizeof(*h));
    h->type = KW_IMG_TYPE_FW;
    h->cpu = image.cpu;
    h->n_ids = 1;
    h->ids[0].chip = image.chip;
    h->ids[0].board = image.board;
    h->payload_size = image.payload_size;
    h->load_addr = image.load_addr;
    h->entry = image.entry;
    h->payload_crc = image.payload_crc;
    h->version = image.version;
    h->rollback = image.rollback;
    h->min_bl1 = image.min_bl1;
    h->min_rom = image.min_rom;
    h->sig_size = image.sig_size;
    c.conf = image.confirmed;
    c.rank = c.conf ? 2u : 1u;     /* never use a KIMG trial word on product data */
    return bl1_start_decoded(slot, &c, image.payload_offset);
}

uint32_t bl1_try_custom(uint32_t slot, kw_boot_decode_fn decode)
{
    uint32_t r;
    if (!SHARE || !decode || slot - 3u >= 2u)
        return KW_RJ_RANGE;
    r = attempt(slot, decode);
    SHARE->reject[slot - 1u] = (uint8_t)r;
    return r;
}
#endif

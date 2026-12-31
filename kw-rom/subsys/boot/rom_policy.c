/* Optional board policy. Standard boards link none of this adapter.
 * 보드 전용 부팅 정책을 선택할 때만 사용하는 어댑터다. */
#include "rom_internal.h"

#ifdef board_boot_policy
static uint32_t slot_type(uint32_t slot)
{
    return slot <= 2u ? KW_IMG_TYPE_BL1 : KW_IMG_TYPE_FW;
}

static int requested(uint32_t slot)
{
    uint32_t request = slot <= 2u ? rom_req : rom_req >> 2;
    return (request & 3u) == 2u - (slot & 1u);
}

uint32_t rom_try_slot(uint32_t slot)
{
    if (slot - 1u >= 4u)
        return KW_RJ_RANGE;
    return rom_boot_pair(slot_type(slot), slot, 1, requested(slot) ? slot : 0u, 1);
}

static void clear_bytes(void *p, size_t n)
{
    uint8_t *b = p;
    while (n--)
        *b++ = 0;
}

/* FNV-1a is only a conservative NOR alias probe. CRC over a header followed
 * by its own CRC can give the same residue for completely different images.
 * 헤더 자체의 CRC를 포함한 블록은 값이 달라도 전체 CRC가 같을 수 있다.
 * 이 값은 NOR 반복 주소 판정 전용이며 이미지 검증에는 쓰지 않는다. */
static uint32_t block_tag(void)
{
    uint32_t i, tag = 2166136261u;
    for (i = 0; i < sizeof(rom_blk); i++)
        tag = (tag ^ rom_blk[i]) * 16777619u;
    return tag;
}

static uint32_t attempt(uint32_t slot, kw_boot_decode_fn decode)
{
    struct kw_boot_image image;
    struct cand c;
    uint32_t r, tag;
    int probe;

    if (medium_read(slot, 0, 1, rom_blk))
        return KW_RJ_READ_HDR;
    /* No assumptions about the offsets of product fields or the decoder's later reads.
     * 제품 필드의 위치와 파서의 추가 읽기에 의존하지 않고 원본 블록을 비교한다. */
    tag = block_tag();
    clear_bytes(&image, sizeof(image));
    r = decode(slot, rom_blk, &image);
    if (r)
        return r >= KW_RJ_READ_HDR && r <= KW_RJ_ROLLBACK ? r : KW_RJ_FLAGS;
    if (image.type != slot_type(slot))
        return KW_RJ_TYPE;
    if (!image.payload_block || image.confirmed > 1u)
        return KW_RJ_RANGE;
    probe = medium_read_partner(slot);
    if (probe < 0 || (probe && tag == block_tag()))
        return KW_RJ_READ_HDR;

    /* Map a verified product record to the fields understood by the loader.
     * No KIMG wire magic, header CRC or state record is inferred from product data.
     * 제품 레코드에서 검증한 값만 전달한다. KIMG 매직, 헤더 CRC, 상태 워드를 합성하지 않는다. */
    clear_bytes(&c.h, sizeof(c.h));
    c.h.type = image.type;
    c.h.cpu = image.cpu;
    c.h.n_ids = 1;
    c.h.ids[0].chip = image.chip;
    c.h.ids[0].board = image.board;
    c.h.payload_size = image.payload_size;
    c.h.load_addr = image.load_addr;
    c.h.entry = image.entry;
    c.h.payload_crc = image.payload_crc;
    c.h.version = image.version;
    c.h.rollback = image.rollback;
    c.h.min_bl1 = image.min_bl1;
    c.h.min_rom = image.min_rom;
    c.h.sig_size = image.sig_size;
    c.conf = image.confirmed;
    c.rank = requested(slot) ? 3u : c.conf ? 2u : 1u;
    return rom_start_decoded(slot, &c, image.payload_block);
}

uint32_t rom_try_custom(uint32_t slot, kw_boot_decode_fn decode)
{
    uint32_t r;
    if (slot - 1u >= 4u || !decode)
        return KW_RJ_RANGE;
    r = attempt(slot, decode);
    SHARE->reject[slot - 1u] = (uint8_t)r;
    return r;
}
#endif

/* kw-rom: images. Checks headers (contract 2.3, in that order), orders the two copies of a pair (contract 4.1), loads
 * the payload to its place in RAM, checks it and starts it. The checks are integrity only (CRC-32) unless the chip
 * names a signature hook: never call the result secure boot.
 * kw-rom의 이미지 처리다. 헤더를 규약 2.3의 순서로 검사하고 한 쌍의 두 복사본에 순위를 매긴 뒤(규약 4.1) 페이로드를 RAM의 지정
 * 위치에 로드해 검사하고 시작한다. 칩이 서명 훅을 지정하지 않으면 무결성(CRC-32)만 확인한다. 그 결과를 절대 보안 부팅이라고
 * 부르면 안 된다. */
#include "rom_internal.h"

uint8_t rom_blk[512] __attribute__((aligned(4)));

#define KIMG_PAYLOAD_BLOCK 8u
#define RND(x) (((uint32_t)(x) + 511u) & ~511u)

static void set_rej(uint32_t slot, uint32_t code)
{
    if (slot - 1u < 4u)
        SHARE->reject[slot - 1u] = (uint8_t)code;
}

/* A nonzero block is supplied only by a board decoder that checked its wire format.
 * 보드가 자체 헤더를 검사한 뒤에도 장치, 버전과 주소 범위 검사는 동일하게 적용한다. */
KW_HOST_STATIC uint32_t hdr_check(const struct kw_img_hdr *h, uint32_t type, uint32_t custom_block)
{
    uint32_t i, max, total;

#ifndef board_boot_policy
    custom_block = 0;  /* standard boards always verify the KIMG header */
#endif
    if (!custom_block) {
        if (h->magic != KW_IMG_MAGIC)
            return KW_RJ_MAGIC;
        if (h->hdr_version != 1)
            return KW_RJ_HDR_VERSION;
        if (kw_crc32(h, 124) != h->hdr_crc)
            return KW_RJ_HDR_CRC;
    }
    if ((type && h->type != type) || h->type - 1u > 1u)
        return KW_RJ_TYPE;
    if (h->flags_req)
        return KW_RJ_FLAGS;
    if (h->cpu > 31 || !((KW_DT_CPU_ACCEPT >> h->cpu) & 1u))
        return KW_RJ_CPU;
    for (i = 0; ; i++) {
        if (i >= h->n_ids || i >= 8)
            return KW_RJ_IDENT;
        if (h->ids[i].chip == KW_DT_CHIP_ID &&
            (!h->ids[i].board || !board_id() || h->ids[i].board == board_id()))
            break;
    }
    max = (h->type == KW_IMG_TYPE_BL1 ? KW_SLOT_BL1 : KW_SLOT_FW) - (KIMG_PAYLOAD_BLOCK << 9);
#ifdef board_boot_policy
    if (custom_block) {
        uint32_t size = h->type == KW_IMG_TYPE_BL1 ? KW_SLOT_BL1 : KW_SLOT_FW;
        if (custom_block >= (size >> 9))
            return KW_RJ_RANGE;
        max = size - (custom_block << 9);
    }
#endif
    if (h->payload_size - 8u > max - 8u || h->sig_size > 4096u)
        return KW_RJ_RANGE;
    total = RND(h->payload_size) + RND(h->sig_size);
    if (total > max || (h->load_addr & 3u) || h->load_addr - KW_DT_CODE_RAM_BASE > KW_DT_CODE_RAM_SIZE ||
        total > KW_DT_CODE_RAM_SIZE - (h->load_addr - KW_DT_CODE_RAM_BASE) ||
        (h->entry & 3u) || h->entry - h->load_addr > h->payload_size - 8u)
        return KW_RJ_RANGE;
    if (h->min_rom > KW_DT_ROM_VERSION)
        return KW_RJ_MIN_ROM;
    if (h->type == KW_IMG_TYPE_FW && h->min_bl1)
        return KW_RJ_MIN_BL1;
#if KW_ROM_HAS_FLOOR
    if (h->rollback < rom_floor(h->type))
        return KW_RJ_ROLLBACK;
#endif
    return 0;
}

static uint32_t examine(uint32_t type, uint32_t slot, uint32_t want, struct cand *c)
{
    uint32_t r;
    int lost;

    c->rank = 0;
    if (slot > 4u)
        return KW_RJ_NONE;              /* no such slot: the medium layer is not asked
                                         * 해당 slot이 없으므로 매체 계층에 요청하지 않는다 */
    if (medium_read(slot, 0, 1, rom_blk))
        return KW_RJ_READ_HDR;
    memcpy(&c->h, rom_blk, sizeof(c->h));
    r = hdr_check(&c->h, type, 0);
    if (r)
        return r;
    if (medium_repeats(slot, &c->h))
        return KW_RJ_READ_HDR;
    /* A power cut in the write of a state word can leave a block that nobody can read, beside an intact image: no word is set
     * then, and what the failed read left in the buffer is not looked at. A stream is broken after a lost block.
     * 상태 워드를 쓰다가 전원이 끊기면 이미지는 온전해도 상태 블록을 읽지 못할 수 있다. 이때는 설정된 워드가 없는 것으로 보고
     * 읽기 실패 후 버퍼에 남은 내용은 확인하지 않는다. 스트림은 블록 하나가 유실되면 끊긴다. */
    lost = medium_read(slot, 1, 1, rom_blk);
    if (lost && !slot)
        return KW_RJ_READ_HDR;
    c->conf = !lost && *(const uint32_t *)(const void *)rom_blk == (c->h.hdr_crc ^ KW_K_CONFIRM);
    c->rank = (uint8_t)(slot && slot == want ? 3 : c->conf ? 2 : 1);
    return KW_RJ_USABLE;
}

KW_HOST_STATIC uint32_t load(uint32_t slot, const struct kw_img_hdr *h, uint32_t block)
{
    uint32_t total = RND(h->payload_size) + RND(h->sig_size);
    uint8_t *p;

    /* Once more, by itself, just before RAM is written: hdr_check() is not trusted here. The first line: the sum did not wrap;
     * the second: a place below the RAM is a very large difference; the last: the table that rom_jump() reads is in the payload.
     * RAM에 쓰기 직전에 별도로 다시 검사한다. 여기서는 hdr_check()를 신뢰하지 않는다. 첫 줄은 합산 시 넘치지 않았는지
     * 확인한다. 두 번째 줄에서는 RAM보다 아래인 위치가 매우 큰 차이로 나타난다. 마지막 줄은 rom_jump()가 읽는 테이블이
     * 페이로드 안에 있는지 검사한다. */
    if (total < h->payload_size ||
        total > KW_DT_CODE_RAM_SIZE || h->load_addr - KW_DT_CODE_RAM_BASE > KW_DT_CODE_RAM_SIZE - total ||
        ((h->load_addr | h->entry) & 3u) || h->payload_size < 8u || h->entry - h->load_addr > h->payload_size - 8u)
        return KW_RJ_RANGE;
    p = ram_ptr(h->load_addr);
    if (medium_read(slot, block, total >> 9, p))
        return KW_RJ_READ_PAYLOAD;
    if (kw_crc32(p, h->payload_size) != h->payload_crc)
        return KW_RJ_PAYLOAD_CRC;
    if (rom_sig_check(h, p, p + RND(h->payload_size)))  /* the checked header, the payload, the signature block in RAM
                                                         * 검사한 헤더, 페이로드와 RAM의 서명 블록 */
        return KW_RJ_SIGNATURE;
    return 0;
}

static void start(uint32_t slot, const struct cand *c) __attribute__((noreturn));
static void start(uint32_t slot, const struct cand *c)
{
    struct kw_share *s = SHARE;
    uint32_t how = !slot ? 4u : c->conf ? 1u : c->rank == 3 ? 2u : 3u;

    set_rej(slot, KW_RJ_BOOTED);
    medium_close();
    if (c->h.type == KW_IMG_TYPE_BL1) {
        s->bl1_slot = (uint8_t)slot;
        s->bl1_how = (uint8_t)how;
        s->bl1_version = c->h.version;
    } else {
        s->fw_slot = (uint8_t)slot;
        s->fw_how = (uint8_t)how;
    }
    if (kw_wdt_arm(how == 2u ? rom_req >> 8 : 0u))    /* starts one for a trial with seconds; 1 = a watchdog runs
                                                       * 초 단위 시간이 지정된 시험 부팅이면 watchdog을 시작한다. 1이면
                                                       * watchdog이 동작 중이다. */
        s->flags |= KW_INFO_F_WDT;
    if (KW_ROM_HAS_SIG && c->h.sig_size)                /* a real hook accepted a signature block
                                                         * 실제 훅이 서명 블록을 승인했다 */
        s->flags |= (uint8_t)(c->h.type == KW_IMG_TYPE_BL1 ? 0x08 : 0x10);
    s->crc = kw_crc32(&s->version, 28);
    rom_jump(c->h.entry);
}

uint32_t rom_boot_pair(uint32_t type, uint32_t slot0, uint32_t nslots, uint32_t want, uint32_t minrank)
{
    struct cand c[2];
    uint32_t i, k, r = 0, first = 0;

    c[0].h.version = 0;
    c[1].h.version = 0;
    c[1].rank = 0;
    for (i = 0; i < nslots && !(i > 1u); i++) {     /* c[] has two, whatever the caller says
                                                     * 호출자가 지정한 값과 관계없이 c[]에는 두 항목이 있다 */
        r = examine(type, slot0 + i, want, &c[i]);
        set_rej(slot0 + i, r);
    }
    if (c[1].rank > c[0].rank || (c[1].rank == c[0].rank && c[1].h.version > c[0].h.version))
        first = 1;
    for (k = 0; k < 2; k++) {
        i = first ^ k;
        if (c[i].rank < minrank)
            continue;
        r = load(slot0 + i, &c[i].h, KIMG_PAYLOAD_BLOCK);
        if (!r)
            start(slot0 + i, &c[i]);
        set_rej(slot0 + i, r);
    }
    return r;
}

#ifdef board_boot_policy
uint32_t rom_start_decoded(uint32_t slot, struct cand *c, uint32_t block)
{
    uint32_t r = hdr_check(&c->h, slot <= 2u ? KW_IMG_TYPE_BL1 : KW_IMG_TYPE_FW, block);
    if (!r)
        r = load(slot, &c->h, block);
    if (!r)
        start(slot, c);
    return r;
}
#endif

/* kw-bl1: from a pair of slots to a running firmware: the header checks of contract 2.3 in their order, the class
 * of each slot (on trial, confirmed, unconfirmed: contract 4.1), the record of a trial start, load, start.
 * No header field is used before the header CRC matched; nothing is started before the payload CRC matched in RAM.
 * kw-bl1이 slot 쌍에서 실행할 펌웨어를 정한다. 규약 2.3 순서대로 헤더를 검사한 뒤 slot별로 시험 중, 확정, 미확정을
 * 구분한다(규약 4.1). 이어서 시험 시작을 기록하고 적재 후 실행한다. 헤더 CRC가 일치해야 헤더 필드를 쓰며 RAM에서 페이로드
 * CRC가 일치하기 전에는 아무것도 시작하지 않는다. */
#include <kw/bl1.h>

uint8_t bl1_blk[512] __attribute__((aligned(4)));

struct cand {
    struct kw_img_hdr h;                /* the header as it was checked: no field is read from the medium twice
                                         * 검사한 그대로의 헤더다. 매체에서 같은 필드를 두 번 읽지 않는다. */
    uint8_t conf, rank, mark;           /* rank: 0 unusable, 1 unconfirmed, 2 confirmed, 3 on trial; mark: tried word to set
                                         * rank는 0 사용 불가, 1 미확정, 2 확정, 3 시험 중이다. mark는 설정할 시도 표시 워드다. */
};

/* Bytes of the 512-byte blocks that hold x bytes; the callers bound x first, so it does not wrap.
 * x바이트를 담는 512바이트 블록들의 총 바이트 수다. 호출자가 먼저 x의 범위를 제한해 값이 넘치지 않는다. */
#define RND(x) (((uint32_t)(x) + 511u) & ~511u)

static void set_rej(uint32_t slot, uint32_t code)
{
    if (slot - 3u < 2u)
        SHARE->reject[slot - 1u] = (uint8_t)code;
}

/* The checks 0x11..0x1B of contract 2.3 for a firmware image: 0, or the code of the first check that fails.
 * 펌웨어 이미지에 규약 2.3의 0x11..0x1B 검사를 적용한다. 0 또는 처음 실패한 검사의 코드를 반환한다. */
KW_HOST_STATIC uint32_t hdr_check(const struct kw_img_hdr *h)
{
    uint32_t i, max = KW_SLOT_FW - 4096u, total;

    if (h->magic != KW_IMG_MAGIC)
        return KW_RJ_MAGIC;
    if (h->hdr_version != 1)
        return KW_RJ_HDR_VERSION;
    if (kw_crc32(h, 124) != h->hdr_crc)
        return KW_RJ_HDR_CRC;
    if (h->type != KW_IMG_TYPE_FW)
        return KW_RJ_TYPE;
    if (h->flags_req)
        return KW_RJ_FLAGS;
    if (h->cpu > 31 || !((KW_DT_CPU_ACCEPT >> h->cpu) & 1u))
        return KW_RJ_CPU;
    for (i = 0; ; i++) {
        if (i >= h->n_ids || i >= 8)
            return KW_RJ_IDENT;
        if (h->ids[i].chip == bl1_chip &&
            (!h->ids[i].board || !board_id() || h->ids[i].board == board_id()))
            break;
    }
    if (h->payload_size - 8u > max - 8u || h->sig_size > 4096u)
        return KW_RJ_RANGE;
    total = RND(h->payload_size) + RND(h->sig_size);
    if (total > max || (h->load_addr & 3u) || h->load_addr - KW_DT_CODE_RAM_BASE > KW_BL1_BASE - KW_DT_CODE_RAM_BASE ||
        total > KW_BL1_BASE - h->load_addr ||
        (h->entry & 3u) || h->entry - h->load_addr > h->payload_size - 8u)
        return KW_RJ_RANGE;
    if (bl1_rom && h->min_rom > bl1_rom)
        return KW_RJ_MIN_ROM;
    if (h->min_bl1 > KW_CFG_BL1_VERSION)
        return KW_RJ_MIN_BL1;
#if KW_BL1_HAS_FLOOR
    if (h->rollback < bl1_floor())
        return KW_RJ_ROLLBACK;
#endif
    return 0;
}

/* Reads and checks the header and the state record of a slot and gives it its rank.
 * slot의 헤더와 상태 기록을 읽어 검사하고 우선순위를 매긴다. */
static uint32_t examine(uint32_t slot, struct cand *c)
{
    const uint32_t *w = (const void *)bl1_blk;
    uint32_t r, i, n = 0, hcrc;
    int lost;

    c->rank = 0;
    if (slot && slot - 3u > 1u)
        return KW_RJ_NONE;              /* neither the stream nor slot 3 or 4: the medium layer is not asked
                                         * 스트림도 slot 3이나 4도 아니므로 매체 계층에 요청하지 않는다. */
    if (medium_read(slot, 0, 1, bl1_blk))
        return KW_RJ_READ_HDR;
    memcpy(&c->h, bl1_blk, sizeof(c->h));
    r = hdr_check(&c->h);
    if (r)
        return r;
    hcrc = c->h.hdr_crc;
    if (medium_repeats(slot, &c->h))
        return KW_RJ_READ_HDR;
    /* A power cut in the write of a state word can leave a block that nobody can read, beside an intact image: no word is set
     * then, and what the failed read left in the buffer is not looked at. A stream is broken after a lost block.
     * 상태 워드를 쓰다가 전원이 끊기면 이미지는 온전해도 상태 블록을 읽지 못할 수 있다. 이때는 설정된 워드가 없는 것으로 보고
     * 읽기 실패 후 버퍼에 남은 내용은 확인하지 않는다. 스트림은 블록 하나가 유실되면 끊긴다. */
    lost = medium_read(slot, 1, 1, bl1_blk);
    if (lost && !slot)
        return KW_RJ_READ_HDR;
    c->conf = !lost && w[0] == (hcrc ^ KW_K_CONFIRM);
    c->rank = (uint8_t)(c->conf ? 2 : 1);
    if (slot && !lost && !c->conf && w[4] == (hcrc ^ KW_K_TRIAL)) {    /* the state words lie 16 bytes apart (contract 2.5)
         * 상태 워드는 16바이트 간격으로 놓인다(규약 2.5). */
        for (i = 4; i--; )                                  /* all four count: one of them may have decayed
                                                             * 하나가 손상되었을 수 있어 네 개 모두 센다. */
            if (w[8 + 4 * i] == (hcrc ^ KW_K_TRIED))
                n++;
            else
                c->mark = (uint8_t)i;                       /* ends as the first word that is not set
                                                             * 끝나면 설정되지 않은 첫 워드를 가리킨다. */
        if (n < KW_CFG_BL1_TRIALS)                              /* so at least one word is left to mark
                                                                 * 따라서 표시할 워드가 적어도 하나 남아 있다. */
            c->rank = 3;
    }
    return KW_RJ_USABLE;
}

/* Records the start of a trial BEFORE the image is loaded: whatever happens next, this start is counted.
 * 이미지를 적재하기 전에 시험 시작을 기록한다. 그 뒤에 무슨 일이 생겨도 이번 시작은 횟수에 포함된다. */
KW_HOST_STATIC int mark(uint32_t slot, uint32_t hcrc, uint32_t word)
{
    uint32_t *w = (void *)bl1_blk, v = hcrc ^ KW_K_TRIED, off = 32u + 16u * word;

    if (word > 3u)
        return -1;                      /* bl1_blk is changed below, before medium_mark() looks at the place
                                         * 아래에서 medium_mark()가 위치를 확인하기 전에 bl1_blk가 바뀐다. */
    if (medium_read(slot, 1, 1, bl1_blk))
        return -1;
    w[off / 4] = v;
    if (medium_mark(slot, off) || medium_read(slot, 1, 1, bl1_blk) || w[off / 4] != v)
        return -1;
    return 0;
}

/* Payload and signature block to load_addr, then the checks 0x20..0x22.
 * 페이로드와 서명 블록을 load_addr에 적재한 뒤 0x20..0x22 검사를 실행한다. */
KW_HOST_STATIC uint32_t load(uint32_t slot, const struct kw_img_hdr *h)
{
    uint32_t total = RND(h->payload_size) + RND(h->sig_size), room = KW_BL1_BASE - KW_DT_CODE_RAM_BASE;
    uint8_t *p;

    /* Once more, by itself, just before RAM is written: hdr_check() is not trusted here. The first line: the sum did not wrap;
     * the second: a place below the RAM is a very large difference; the last: the table that bl1_jump() reads is in the payload.
     * RAM에 쓰기 직전에 hdr_check()에 의존하지 않고 별도로 한 번 더 검사한다. 첫 줄은 합이 넘치지 않았는지 확인한다. 둘째
     * 줄에서는 RAM 아래 주소라면 차이가 매우 크게 나온다. 마지막 줄은 bl1_jump()가 읽는 표가 페이로드 안에 있는지 확인한다. */
    if (total < h->payload_size ||
        total > room || h->load_addr - KW_DT_CODE_RAM_BASE > room - total ||
        ((h->load_addr | h->entry) & 3u) || h->payload_size < 8u || h->entry - h->load_addr > h->payload_size - 8u)
        return KW_RJ_RANGE;
    p = ram_ptr(h->load_addr);
    if (medium_read(slot, 8, total >> 9, p))
        return KW_RJ_READ_PAYLOAD;
    if (kw_crc32(p, h->payload_size) != h->payload_crc)
        return KW_RJ_PAYLOAD_CRC;
    if (KW_CFG_BL1_SIG_REQUIRED && !h->sig_size)
        return KW_RJ_SIGNATURE;
    if (bl1_sig_check(h, p, p + RND(h->payload_size)))  /* the checked header, the payload, the signature block in RAM
                                                         * 검사한 헤더, 페이로드와 RAM의 서명 블록 */
        return KW_RJ_SIGNATURE;
    return 0;
}

/* The point of no return: storage idle, information block completed, jump.
 * 되돌릴 수 없는 시점이다. 저장장치를 유휴 상태로 두고 정보 블록을 완성한 뒤 점프한다. */
static void start(uint32_t slot, const struct cand *c) __attribute__((noreturn));
static void start(uint32_t slot, const struct cand *c)
{
    struct kw_share *s = SHARE;
    uint32_t medium, how = !slot ? 4u : c->conf ? 1u : c->rank == 3 ? 2u : 3u;

    set_rej(slot, KW_RJ_BOOTED);
    medium = medium_close();
    if (KW_DT_BOOT_STREAM && medium == KW_MEDIUM_STREAM)
        stream_reply(1, 0);
    if (slot || !s->medium)
        s->medium = (uint8_t)medium;           /* the medium of the firmware slot, wherever BL1 itself came from (contract 5.2)
                                                * BL1 자체가 어디서 왔든 펌웨어 slot의 매체를 쓴다(규약 5.2). */
    s->fw_slot = (uint8_t)slot;
    s->fw_how = (uint8_t)how;
    if (kw_wdt_arm(how == 2u ? bl1_wdt : 0u))           /* starts one for a trial with seconds; 1 = a watchdog runs
                                                         * 초 단위 시간이 지정된 시험 부팅이면 watchdog을 시작한다. 1이면
                                                         * watchdog이 동작 중이다. */
        s->flags |= KW_INFO_F_WDT;
    if (KW_BL1_HAS_SIG && c->h.sig_size)                /* a real hook accepted a signature block
                                                         * 실제 훅이 서명 블록을 승인했다 */
        s->flags |= KW_INFO_F_FW_SIG;
    s->crc = kw_crc32(&s->version, 28);
    bl1_jump(c->h.entry);
}

uint32_t bl1_boot_pair(uint32_t slot0, uint32_t nslots)
{
    struct cand c[2];
    uint32_t i, k, r = 0, first;

    c[0].h.version = 0;
    c[1].h.version = 0;
    c[1].rank = 0;
    for (i = 0; i < nslots && !(i > 1u); i++) {     /* c[] has two, whatever the caller says
                                                     * 호출자가 지정한 값과 관계없이 c[]에는 두 항목이 있다 */
        r = examine(slot0 + i, &c[i]);
        set_rej(slot0 + i, r);
    }
again:
    first = c[1].rank > c[0].rank || (c[1].rank == c[0].rank && c[1].h.version > c[0].h.version);
    for (k = 0; k < 2; k++) {
        i = first ^ k;
        if (!c[i].rank)
            continue;
        if (c[i].rank == 3 && mark(slot0 + i, c[i].h.hdr_crc, c[i].mark)) {
            c[i].rank = 1;              /* the start cannot be recorded: no trial, the slot counts as unconfirmed
                                         * 시작을 기록할 수 없어 시험하지 않고 해당 slot을 미확정으로 본다. */
            goto again;
        }
        r = load(slot0 + i, &c[i].h);
        if (!r)
            start(slot0 + i, &c[i]);
        set_rej(slot0 + i, r);
        c[i].rank = 0;
    }
    return r;
}

/* kw-bl1: from a pair of slots to a running firmware: the header checks of contract 2.3 in their order, the class
 * of each slot (on trial, confirmed, unconfirmed: contract 4.1), the record of a trial start, load, start.
 * No header field is used before the header CRC matched; nothing is started before the payload CRC matched in RAM. */
#include <kw/bl1.h>

uint8_t bl1_blk[512] __attribute__((aligned(4)));

struct cand {
    struct kw_img_hdr h;                /* the header as it was checked: no field is read from the medium twice */
    uint8_t conf, rank, mark;           /* rank: 0 unusable, 1 unconfirmed, 2 confirmed, 3 on trial; mark: tried word to set */
};

/* Bytes of the 512-byte blocks that hold x bytes; the callers bound x first, so it does not wrap. */
#define RND(x) (((uint32_t)(x) + 511u) & ~511u)

static void set_rej(uint32_t slot, uint32_t code)
{
    if (slot - 3u < 2u)
        SHARE->reject[slot - 1u] = (uint8_t)code;
}

/* The checks 0x11..0x1B of contract 2.3 for a firmware image: 0, or the code of the first check that fails. */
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

/* Reads and checks the header and the state record of a slot and gives it its rank. */
static uint32_t examine(uint32_t slot, struct cand *c)
{
    const uint32_t *w = (const void *)bl1_blk;
    uint32_t r, i, n = 0, hcrc;
    int lost;

    c->rank = 0;
    if (slot && slot - 3u > 1u)
        return KW_RJ_NONE;              /* neither the stream nor slot 3 or 4: the medium layer is not asked */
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
     * then, and what the failed read left in the buffer is not looked at. A stream is broken after a lost block. */
    lost = medium_read(slot, 1, 1, bl1_blk);
    if (lost && !slot)
        return KW_RJ_READ_HDR;
    c->conf = !lost && w[0] == (hcrc ^ KW_K_CONFIRM);
    c->rank = (uint8_t)(c->conf ? 2 : 1);
    if (slot && !lost && !c->conf && w[4] == (hcrc ^ KW_K_TRIAL)) {    /* the state words lie 16 bytes apart (contract 2.5) */
        for (i = 4; i--; )                                  /* all four count: one of them may have decayed */
            if (w[8 + 4 * i] == (hcrc ^ KW_K_TRIED))
                n++;
            else
                c->mark = (uint8_t)i;                       /* ends as the first word that is not set */
        if (n < KW_CFG_BL1_TRIALS)                              /* so at least one word is left to mark */
            c->rank = 3;
    }
    return KW_RJ_USABLE;
}

/* Records the start of a trial BEFORE the image is loaded: whatever happens next, this start is counted. */
KW_HOST_STATIC int mark(uint32_t slot, uint32_t hcrc, uint32_t word)
{
    uint32_t *w = (void *)bl1_blk, v = hcrc ^ KW_K_TRIED, off = 32u + 16u * word;

    if (word > 3u)
        return -1;                      /* bl1_blk is changed below, before medium_mark() looks at the place */
    if (medium_read(slot, 1, 1, bl1_blk))
        return -1;
    w[off / 4] = v;
    if (medium_mark(slot, off) || medium_read(slot, 1, 1, bl1_blk) || w[off / 4] != v)
        return -1;
    return 0;
}

/* Payload and signature block to load_addr, then the checks 0x20..0x22. */
KW_HOST_STATIC uint32_t load(uint32_t slot, const struct kw_img_hdr *h)
{
    uint32_t total = RND(h->payload_size) + RND(h->sig_size), room = KW_BL1_BASE - KW_DT_CODE_RAM_BASE;
    uint8_t *p;

    /* Once more, by itself, just before RAM is written: hdr_check() is not trusted here. The first line: the sum did not wrap;
     * the second: a place below the RAM is a very large difference; the last: the table that bl1_jump() reads is in the payload. */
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
    if (bl1_sig_check(h, p, p + RND(h->payload_size)))  /* the checked header, the payload, the signature block in RAM */
        return KW_RJ_SIGNATURE;
    return 0;
}

/* The point of no return: storage idle, information block completed, jump. */
static void start(uint32_t slot, const struct cand *c) __attribute__((noreturn));
static void start(uint32_t slot, const struct cand *c)
{
    struct kw_share *s = SHARE;
    uint32_t how = !slot ? 4u : c->conf ? 1u : c->rank == 3 ? 2u : 3u;

    set_rej(slot, KW_RJ_BOOTED);
    medium_close();
    if (slot || !s->medium)
        s->medium = (uint8_t)medium_cur();     /* the medium of the firmware slot, wherever BL1 itself came from (contract 5.2) */
    s->fw_slot = (uint8_t)slot;
    s->fw_how = (uint8_t)how;
    if (kw_wdt_arm(how == 2u ? bl1_wdt : 0u))           /* starts one for a trial with seconds; 1 = a watchdog runs */
        s->flags |= KW_INFO_F_WDT;
    if (KW_BL1_HAS_SIG && c->h.sig_size)                /* a real hook accepted a signature block */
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
    for (i = 0; i < nslots && !(i > 1u); i++) {     /* c[] has two, whatever the caller says */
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
            c[i].rank = 1;              /* the start cannot be recorded: no trial, the slot counts as unconfirmed */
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

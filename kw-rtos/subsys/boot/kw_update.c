/* kw-rtos: writes images into the boot slots, starts trials and confirms them (kw/update.h). The formats of header and state
 * record and the order of all writes are those of the boot contract: the state record goes in before the header (4.2). An error or
 * a loss of power at any point leaves the slot under work without a header that a loader accepts, or with the complete image and
 * its word "trial", with which it starts on trial only. */
#include <stddef.h>
#include <string.h>
#include <devicetree_generated.h>
#include <kw/boot.h>
#include <kw/crc.h>
#include <kw/guard.h>
#include <kw/kw.h>
#include <kw/kw_export.h>
#include <kw/storage.h>
#include <kw/update.h>

/* ---- the slots of the devicetree against the table of the boot contract, by the compiler ---- */
#if !defined(KW_DT_SLOT3_START) || !defined(KW_DT_SLOT4_START)
#error "KW_CFG_UPDATE=1 needs the partitions with kw,index 3 and 4 in the devicetree"
#endif
#ifndef KW_BOOT_CHIP_ID
#error "KW_CFG_UPDATE=1 needs the identity of the build: the boot ids of the chip in soc.cmake and of the board in board.cmake (doc/BUILD.md)"
#endif
/* The medium, KW_BOOT_MEDIUM_*. All slots are on one storage device; the generator refuses anything else. */
#if KW_DT_SLOT_UNIT == 1
#define UPDATE_MEDIUM 3
#elif KW_DT_SLOT3_HWPART == 1
#define UPDATE_MEDIUM 1
#else
#define UPDATE_MEDIUM 2
#endif
#if KW_CFG_EMMC_BOOT_WP && UPDATE_MEDIUM == 1
#error "KW_CFG_EMMC_BOOT_WP=1 protects the boot areas of the eMMC, and the slots of this board are there: no update could be written"
#endif
#define ON_NOR (UPDATE_MEDIUM == 3)
#if ON_NOR
#include <kw/drivers/flash.h>
#endif
#define SLOT_AT(n, area, boot, user, nor, blocks) _Static_assert( \
    KW_DT_SLOT##n##_HWPART == (UPDATE_MEDIUM == 1 ? (area) : 0) && \
    KW_DT_SLOT##n##_START == (UPDATE_MEDIUM == 1 ? (boot) : UPDATE_MEDIUM == 2 ? (user) : (nor)) && \
    KW_DT_SLOT##n##_COUNT == (ON_NOR ? (blocks) * 512 : (blocks)), "slot " #n " is not where boot contract 3 puts it")
#ifdef KW_DT_SLOT1_START                /* a board whose BL1 is never updated has no slots 1 and 2 */
SLOT_AT(1, 1, 0, 2048, 0x00000, 128);
#endif
#ifdef KW_DT_SLOT2_START
SLOT_AT(2, 2, 0, 2176, 0x10000, 128);
#endif
SLOT_AT(3, 1, 128, 2304, 0x20000, 896);
SLOT_AT(4, 2, 128, 3200, 0x90000, 896);

/* ---- formats ---- */
#define BLOCK        512u
#define STATE_AT     512u               /* offset of the state record in a slot */
#define PAYLOAD_AT   4096u              /* the head in front of it is erased alone on a NOR flash */
#define SIG_MAX      4096u
#define ROUND_UP(n, unit) (((n) + (unit) - 1u) & ~((unit) - 1u))

#define HDR_MAGIC    0x474D494Bu
/* State words, each in a unit of 16 bytes: set if equal to hdr_crc ^ marks[]. The word "tried" is there WORDS_TRIED times. */
enum { WORD_CONFIRM, WORD_TRIAL, WORD_TRIED, WORDS_TRIED = 4, WORDS = WORD_TRIED + WORDS_TRIED };
static const uint32_t marks[] = { 0x4B4F4B4Fu, 0x4C495254u, 0x44495254u };

struct image_head {
    uint32_t magic;
    uint8_t  hdr_version, type, cpu, n_ids;
    uint16_t flags_opt, flags_req;
    uint32_t payload_size, load_addr, entry, version, rollback, min_bl1;
    uint16_t min_rom, sig_size;
    uint32_t stamp, payload_crc;
    struct { uint16_t chip, board; } ids[8];
    uint32_t reserved[11];
    uint32_t hdr_crc;                   /* of the bytes before */
};
_Static_assert(sizeof(struct image_head) == 128 && offsetof(struct image_head, hdr_crc) == 124, "a data format");
_Static_assert(sizeof(struct kw_update_slot) == 24 && offsetof(struct kw_update, buf) % 4u == 0u, "sizes that the header states");

/* Reasons to refuse a slot, contract 2.3. */
enum { BAD_READ = 0x10, BAD_MAGIC, BAD_HDR_VERSION, BAD_HDR_CRC, BAD_TYPE, BAD_FLAGS, BAD_CPU, BAD_ID, BAD_RANGE, BAD_ROM, BAD_BL1,
       BAD_ROLLBACK };

/* What the functions below learn from a header and a state record. */
struct view {
    struct kw_update_slot s;
    uint32_t min_bl1;
    uint32_t total;                     /* bytes of the image file */
    uint8_t record;                     /* KW_UPD_NEW to _CONFIRMED: what the state record says, also of an image that is refused
                                         * here; KW_UPD_NEW if it cannot be read; 0 without an intact header */
    uint8_t keep;                       /* 1: confirmed, or it cannot be read and nobody knows */
};

static kw_mutex_t lock = { .waitq = { &lock.waitq, &lock.waitq } };     /* what kw_mutex_init() makes. Protects upd and all
                                                                       * that a call does with the slots */
static struct {
    struct kw_update *writer;           /* the open update */
    uint32_t fw_version;                /* of the running firmware */
    uint8_t ready;                      /* kw_update_init() has returned KW_OK */
    uint8_t result;                     /* enum kw_update_result */
    uint8_t tidy;                       /* KW_UPDATE_*, ORed: the confirmation of this start still has to look at the other slot
                                         * of these types */
    uint8_t target;                     /* the slot that the open update writes, as kw_update_begin() has chosen it */
    union {
        uint8_t b[BLOCK];
        uint32_t w[BLOCK / 4u];
        struct image_head head;
    } block;                            /* the one block buffer; every helper below that reads or writes may use it */
} upd;

__attribute__((weak)) uint32_t kw_board_boot_id(void)
{
    return KW_BOOT_BOARD_ID;
}

/* ---- the medium: offsets inside a slot in bytes; on an eMMC whole blocks ---- */
static uint32_t room_of(uint32_t slot) { return slot <= 2u ? 0x10000u : 0x70000u; }

/* 1: whole units inside the slot, whose size is that of the boot contract. The partition layer compares with the devicetree. */
static int in_slot(const struct kw_partition *p, uint32_t off, uint32_t len)
{
    return KW_GUARD_CHECK(UPDATE_L3, p->index - 1u < 4u && kw_span_ok(off, len, room_of(p->index)) && (off | len) % KW_DT_SLOT_UNIT == 0u);
}

/* The whole block buffer. */
static void fill(int byte) { memset(upd.block.b, byte, BLOCK); }

/* One block, into the block buffer. Read once more after an error: too much follows from "cannot be read" for a single one. */
static int slot_read(const struct kw_partition *p, uint32_t off)
{
    int r, again = 1;

    if (!in_slot(p, off, BLOCK))
        return KW_EINVAL;
    do
        r = kw_part_read(p, off / KW_DT_SLOT_UNIT, upd.block.b, BLOCK / KW_DT_SLOT_UNIT);
    while (r == KW_EIO && again-- != 0);
    return r;
}

static int slot_write(const struct kw_partition *p, uint32_t off, const void *buf, uint32_t len)
{
    return in_slot(p, off, len) ? kw_part_write(p, off / KW_DT_SLOT_UNIT, buf, len / KW_DT_SLOT_UNIT) : KW_EINVAL;
}

#if ON_NOR
static int slot_erase(const struct kw_partition *p, uint32_t off, uint32_t len)
{
    return in_slot(p, off, len) ? kw_part_erase(p, off, len) : KW_EINVAL;
}
#endif

/* The slots are closed for writing (kw/guard.h). A call opens the one that it writes next, so at most one is open, and leave()
 * closes it. */
static const uint8_t slot_guard[5] = {
    0xFFu,
#ifdef KW_DT_SLOT1_START
    [1] = KW_DT_SLOT1_GUARD,
#else
    [1] = 0xFFu,
#endif
#ifdef KW_DT_SLOT2_START
    [2] = KW_DT_SLOT2_GUARD,
#else
    [2] = 0xFFu,
#endif
    [3] = KW_DT_SLOT3_GUARD, [4] = KW_DT_SLOT4_GUARD,
};
static void guard_close(void)
{
    uint32_t slot;

    for (slot = 1; slot <= 4u; slot++)
        kw_guard_close(slot_guard[slot]);
}
static int guard_open(uint32_t slot)
{
    guard_close();
    return kw_guard_open(slot_guard[slot], KW_GUARD_KEY(slot_guard[slot]));
}

/* Opens the slot, until another one is opened or the call ends. KW_EPROT if the flash chip would ignore a write to its first len
 * bytes. A flash that knows no protection has none. */
static int slot_open(const struct kw_partition *p, uint32_t len)
{
#if ON_NOR
    struct kw_flash_prot q = { .ask = { p->start, len } };
    int r = kw_flash_protection(kw_storage[p->storage], &q);

    if (r != KW_OK && r != KW_ENOTSUP)
        return r;
    if (r == KW_OK && q.hit)
        return KW_EPROT;
#else
    (void)len;
#endif
    return guard_open(p->index);
}

/* Sets one word of the state record of the image with this header CRC and reads it back. An eMMC block that a power cut has left
 * unreadable is written anew for the word "confirm" only: it says all there is to say, while a trial must not forget that it was. */
static int set_word(const struct kw_partition *p, uint32_t word, uint32_t hdr_crc)
{
    uint32_t value = hdr_crc ^ marks[word];
    int r;
#if ON_NOR
    r = slot_write(p, STATE_AT + 16u * word, &value, sizeof value);     /* no erase: only bits that are still 1 can change */
#else
    r = slot_read(p, STATE_AT);
    if (r != KW_OK) {
        if (r != KW_EIO || word != WORD_CONFIRM)
            return r;
        fill(0xFF);
    }
    upd.block.w[4u * word] = value;
    r = slot_write(p, STATE_AT, upd.block.b, BLOCK);
#endif
    if (r == KW_OK)
        r = kw_part_sync(p);
    if (r == KW_OK)
        r = slot_read(p, STATE_AT);
    return r != KW_OK ? r : upd.block.w[4u * word] == value ? KW_OK : KW_EIO;
}

/* Destroys the header. On a NOR flash by programming it to 0: an erase that is cut short may leave the old header readable
 * beside a state record that has lost its last words, and a trial that failed would start again. KW_EIO if the old one is still
 * there although the device said that it took the write; a header that nobody can read starts nothing either. */
static int wipe(const struct kw_partition *p)
{
    int r;

    fill(0);
    r = slot_write(p, 0, upd.block.b, ON_NOR ? sizeof(struct image_head) : BLOCK);
    if (r == KW_OK)
        r = kw_part_sync(p);
    if (r != KW_OK)
        return r;
    r = slot_read(p, 0);
    return r == KW_EIO ? KW_OK : r != KW_OK ? r : upd.block.head.magic == 0u ? KW_OK : KW_EIO;
}

/* Destroys the header and makes room for an image file of `total` bytes. */
static int clear_slot(const struct kw_partition *p, uint32_t total)
{
    int r = total >= PAYLOAD_AT && total <= room_of(p->index) ? wipe(p) : KW_EINVAL;

    if (r != KW_OK)
        return r;
#if ON_NOR
    r = slot_erase(p, 0, PAYLOAD_AT);
    return r == KW_OK ? slot_erase(p, PAYLOAD_AT, ROUND_UP(total, 4096u) - PAYLOAD_AT) : r;
#else
    (void)total;
    fill(0);
    r = slot_write(p, STATE_AT, upd.block.b, BLOCK);
    return r == KW_OK ? kw_part_sync(p) : r;
#endif
}

/* Reads the payload in the slot and compares its CRC with the header `head`. KW_EIO if they differ. */
static int check_payload(const struct kw_partition *p, const uint8_t *head)
{
    uint32_t size, want, off, n, crc = 0;
    int r = KW_OK;

    memcpy(&upd.block.head, head, sizeof upd.block.head);
    size = upd.block.head.payload_size;
    want = upd.block.head.payload_crc;
    for (off = 0; off < size && r == KW_OK; off += n) {
        n = size - off < BLOCK ? size - off : BLOCK;
        r = slot_read(p, PAYLOAD_AT + off);
        crc = kw_crc32(crc, upd.block.b, n);
    }
    if (r == KW_OK && crc != want)
        r = KW_EIO;
    return r;
}

/* The payload is on the medium: checks it against the header, then writes the state record with this one word (WORDS: none) and
 * the header, the header last. */
static int seal(const struct kw_partition *p, const uint8_t *head, uint32_t word)
{
    uint32_t id;
#if !ON_NOR
    uint32_t i;
#endif
    int r = kw_part_sync(p);

    if (r == KW_OK)
        r = check_payload(p, head);
    if (r != KW_OK)
        return r;
    memcpy(&id, head + offsetof(struct image_head, hdr_crc), sizeof id);
#if ON_NOR
    if (word < WORDS)
        r = set_word(p, word, id);
    if (r == KW_OK)
        r = slot_write(p, 0, head, sizeof(struct image_head));
#else
    fill(0xFF);
    if (word < WORDS)
        upd.block.w[4u * word] = id ^ marks[word];
    r = slot_write(p, STATE_AT, upd.block.b, BLOCK);
    if (r == KW_OK)
        r = kw_part_sync(p);            /* a device with a cache may write the later block first */
    if (r == KW_OK)
        r = slot_read(p, STATE_AT);
    for (i = 0; i < WORDS && r == KW_OK; i++)
        if (upd.block.w[4u * i] != (i == word ? id ^ marks[word] : 0xFFFFFFFFu))
            r = KW_EIO;
    if (r == KW_OK) {
        fill(0xFF);
        memcpy(upd.block.b, head, sizeof(struct image_head));
        r = slot_write(p, 0, upd.block.b, BLOCK);
    }
#endif
    if (r == KW_OK)
        r = kw_part_sync(p);
    if (r == KW_OK)
        r = slot_read(p, 0);
    if (r == KW_OK && memcmp(upd.block.b, head, sizeof(struct image_head)) != 0)
        r = KW_EIO;
    if (r != KW_OK)
        (void)wipe(p);                  /* an image that was reported as failed must not start */
    return r;
}

/* ---- slots ---- */
static uint32_t type_of(uint32_t slot) { return slot <= 2u ? KW_UPDATE_BL1 : KW_UPDATE_FIRMWARE; }
static uint32_t other(uint32_t slot) { return slot <= 2u ? 3u - slot : 7u - slot; }

/* What the information block says about the stage of this type. Behind a valid block only, like the next three. */
static const uint8_t *stage(uint32_t type)
{
    _Static_assert(offsetof(struct kw_boot_info, fw_slot) == offsetof(struct kw_boot_info, bl1_slot) + 2 &&
                   offsetof(struct kw_boot_info, bl1_how) == offsetof(struct kw_boot_info, bl1_slot) + 1 &&
                   offsetof(struct kw_boot_info, fw_how) == offsetof(struct kw_boot_info, fw_slot) + 1, "slot, how; slot, how");

    return (const uint8_t *)kw_boot_info() + offsetof(struct kw_boot_info, bl1_slot) + 2u * (type - KW_UPDATE_BL1);
}

/* The slot of this medium that the system runs from, 0: none. */
static uint32_t running(uint32_t type)
{
    return kw_boot_info()->medium == UPDATE_MEDIUM ? stage(type)[0] : 0u;
}

/* KW_BOOT_HOW_*. */
static uint32_t how(uint32_t type)
{
    return stage(type)[1];
}

/* 1: a BL1 loads the firmware. 0: the ROM does. */
static int behind_bl1(void)
{
    return kw_boot_info()->bl1_how != KW_BOOT_HOW_NONE;
}

/* 1: something can start the image in this slot on trial. The ROM does it for a request only, which the RAM has to keep over the
 * reset; a BL1 goes by the word on the medium. */
static int can_try(uint32_t slot)
{
    return !KW_CFG_BOOT_NO_RETAINED_RAM || (slot > 2u && behind_bl1());
}

/* The checks 0x11 to 0x1B of the contract, in its order, on the header in upd.block. Returns the first that fails, or 0. Fills
 * in what the header says as soon as its CRC is right. Sizes are compared before they are added: nothing can wrap.
 * A slot that runs is asked only for what the calls below rely on. A loader has judged the rest, and it need not know the board
 * or the floors as this image does: refused here, what runs could never be confirmed. */
static uint32_t check_head(uint32_t slot, struct view *v)
{
    const struct image_head *h = &upd.block.head;
    const struct kw_boot_info *info = kw_boot_info();
    uint32_t room = room_of(slot) - PAYLOAD_AT, board = kw_board_boot_id();
    uint32_t base = KW_DT_CODE_RAM_BASE, size = KW_DT_CODE_RAM_SIZE, i, need;

    if (h->magic != HDR_MAGIC)
        return BAD_MAGIC;
    if (h->hdr_version != 1u)
        return BAD_HDR_VERSION;
    if (h->hdr_crc != kw_crc32(0, h, offsetof(struct image_head, hdr_crc)))
        return BAD_HDR_CRC;
    v->s.type = h->type;
    v->s.version = h->version;
    v->s.payload_size = h->payload_size;
    v->s.hdr_crc = h->hdr_crc;
    v->s.rollback = h->rollback;
    v->min_bl1 = h->min_bl1;
    if (h->type != type_of(slot))
        return BAD_TYPE;
    if (!v->s.running && h->flags_req != 0u)
        return BAD_FLAGS;
    if (!v->s.running && (h->cpu > 31u || !(((uint32_t)KW_BOOT_CPU_ACCEPT >> h->cpu) & 1u)))
        return BAD_CPU;
    for (i = 0; !v->s.running; i++) {
        if (i == h->n_ids || i == 8u)
            return BAD_ID;
        if (h->ids[i].chip == info->rom >> 16 && (h->ids[i].board == 0u || board == 0u || h->ids[i].board == board))
            break;
    }
    if (h->payload_size < 8u || h->payload_size > room || h->sig_size > SIG_MAX)
        return BAD_RANGE;
    need = ROUND_UP(h->payload_size, BLOCK) + ROUND_UP((uint32_t)h->sig_size, BLOCK);       /* whole blocks are loaded */
    if (type_of(slot) == KW_UPDATE_BL1) {
        base += size - KW_DT_LOADER_RAM_SIZE;
        size = KW_DT_LOADER_RAM_SIZE;
    } else if (behind_bl1()) {
        size -= KW_DT_LOADER_RAM_SIZE;
    }
    if (need > room || need > size || h->load_addr % 4u != 0u || h->load_addr < base || h->load_addr - base > size - need ||
        h->entry % 4u != 0u || h->entry < h->load_addr || h->entry - h->load_addr > h->payload_size - 8u)
        return BAD_RANGE;
    v->total = PAYLOAD_AT + need;
    if (v->s.running)
        return 0;
    if (h->min_rom > (info->rom & 0xFFFFu))
        return BAD_ROM;
    if (type_of(slot) == KW_UPDATE_FIRMWARE && h->min_bl1 > (behind_bl1() ? info->bl1_version : 0u))
        return BAD_BL1;
#if KW_CFG_BOOT_ROLLBACK
    if (h->rollback < kw_soc_rollback_get(h->type))
        return BAD_ROLLBACK;
#endif
    return 0;
}

/* The state record is in upd.block, the header CRC in *v, whose record is KW_UPD_NEW. */
static void read_record(struct view *v)
{
    uint32_t i, n = 0;

    for (i = 0; i < WORDS_TRIED; i++)
        n += upd.block.w[4u * (WORD_TRIED + i)] == (v->s.hdr_crc ^ marks[WORD_TRIED]);
    v->s.tried = (uint8_t)n;
    if (upd.block.w[4u * WORD_CONFIRM] == (v->s.hdr_crc ^ marks[WORD_CONFIRM]))
        v->record = KW_UPD_CONFIRMED;
    else if (upd.block.w[4u * WORD_TRIAL] == (v->s.hdr_crc ^ marks[WORD_TRIAL]))
        v->record = n != 0u ? KW_UPD_TRIED : KW_UPD_PENDING;
}

/* Reads header and state record of a slot. As for a loader (contract 2.3) a header that cannot be read makes the slot unusable, and
 * a state record that cannot be read has no word set: KW_UPD_NEW, with the reject code BAD_READ, because nobody knows what it said.
 * Any other trouble of the device is an error. */
static int look(uint32_t slot, struct view *v)
{
    const struct kw_partition *p = kw_part_find(slot);
    uint32_t i;
    int r;

    memset(v, 0, sizeof *v);
    if (p == NULL)
        return KW_ENODEV;
    v->s.slot = (uint8_t)slot;
    v->s.running = slot == running(type_of(slot));
    r = slot_read(p, 0);
    if (r == KW_OK) {
        for (i = 1; i < BLOCK / 4u && upd.block.w[i] == upd.block.w[0]; i++)
            ;
        if (i == BLOCK / 4u && (upd.block.w[0] == 0u || upd.block.w[0] == 0xFFFFFFFFu))
            return KW_OK;               /* v is KW_UPD_EMPTY */
        v->s.reject = (uint8_t)check_head(slot, v);
        if (v->s.reject == 0u || v->s.reject > BAD_HDR_CRC) {
            v->record = KW_UPD_NEW;
            r = slot_read(p, STATE_AT);
            if (r == KW_OK)
                read_record(v);
            else if (r == KW_EIO && v->s.reject != 0u)
                r = KW_OK;              /* the header is reason enough */
        }
    }
    v->s.state = v->s.reject != 0u || v->record == 0u ? KW_UPD_INVALID : v->record;
    v->keep = v->s.state == KW_UPD_CONFIRMED;
    if (r == KW_EIO) {
        v->s.reject = BAD_READ;
        v->keep = 1;
        r = KW_OK;
    }
    return r;
}

/* Looks at all slots: v[1] to v[4]. A slot that the board does not have, and v[0], is empty and has the number 0; so the index
 * may be "the slot that runs" without a test. */
static int scan(struct view v[5])
{
    uint32_t slot;
    int r = KW_OK;

    memset(v, 0, 5u * sizeof *v);
    for (slot = 1; slot <= 4u && r == KW_OK; slot++)
        if (kw_part_find(slot) != NULL)
            r = look(slot, &v[slot]);
    return r;
}

/* The slots that wait for a trial or for the end of one, slot n as bit n. A running trial is KW_UPD_PENDING if the ROM has started
 * it and KW_UPD_TRIED if a BL1 has. Something installed beside the latter would be taken for the trial that came back, see
 * look_at_start(). */
static uint32_t pending(const struct view v[5])
{
    uint32_t slot, found = 0;

    for (slot = 1; slot <= 4u; slot++)
        found |= (uint32_t)(v[slot].s.state == KW_UPD_PENDING || (v[slot].s.state == KW_UPD_TRIED && v[slot].s.running &&
                                                                  how(type_of(slot)) == KW_BOOT_HOW_TRIAL)) << slot;
    return found;
}

/* KW_OK if the image in the slot may be destroyed. KW_EPERM: it is the only confirmed one of its pair. KW_EIO: it may be that. */
static int expendable(const struct view v[5], uint32_t slot)
{
    if (!v[slot].keep || v[other(slot)].s.state == KW_UPD_CONFIRMED)
        return KW_OK;
    return v[slot].s.reject == BAD_READ ? KW_EIO : KW_EPERM;
}

/* Can the partition be written, and all of the slot? */
static int writable(uint32_t slot)
{
    const struct kw_partition *p = kw_part_find(slot);
    struct kw_storage_geometry g;
    int r;

    if (p == NULL)
        return KW_ENODEV;
    r = kw_part_geometry(p, &g);
    if (r != KW_OK)
        return r;
    if (g.flags & KW_STORAGE_F_READ_ONLY)
        return KW_EPERM;
#if ON_NOR
    if (g.erase_units == 0u || PAYLOAD_AT % g.erase_units != 0u)
        return KW_EINVAL;
#endif
    return slot_open(p, room_of(slot));
}

/* ---- calls ---- */
static int leave(int r)
{
    guard_close();
    (void)kw_mutex_unlock(&lock);
    return r;
}

/* The lock is held behind KW_OK only. */
static int enter(void)
{
    int r = kw_mutex_lock(&lock, KW_FOREVER);

    return r != KW_OK ? r : upd.ready ? KW_OK : leave(KW_ENODEV);
}

static int look_at_start(void)
{
    const struct kw_boot_info *info = kw_boot_info();
    struct view v[5];
    uint32_t slot, waits = 0, waiting = 0, tried = 0, result = KW_UPD_R_NONE;
    int r;

    /* Contract 5.2: nobody could say which slot must not be written. 0 is no slot: that stage came by stream. */
    if (info == NULL || info->medium < KW_BOOT_MEDIUM_EMMC_BOOT || info->medium > KW_BOOT_MEDIUM_STREAM ||
        (info->medium == UPDATE_MEDIUM && (info->bl1_slot > 2u || (info->fw_slot != 0u && info->fw_slot - 3u > 1u))))
        return KW_ENODEV;
    r = scan(v);
    if (r != KW_OK)
        return r;
    slot = running(KW_UPDATE_FIRMWARE);
    upd.fw_version = v[slot].s.hdr_crc != 0u ? v[slot].s.version : KW_CFG_BOOT_VERSION;
    for (slot = 1; slot <= 4u; slot++) {
        tried += v[slot].record == KW_UPD_TRIED;
        if (v[slot].record == KW_UPD_PENDING) {
            waits++;
            waiting = slot;
        }
    }
    if (info->fw_how == KW_BOOT_HOW_TRIAL || info->bl1_how == KW_BOOT_HOW_TRIAL) {
        result = KW_UPD_R_TRIAL;
    } else if ((kw_boot_request_bits() & KW_BOOT_REQ_TRIAL_SENT) && waits + tried != 0u) {
        /* Without such a slot the trial ended well: the reset came between the confirm word and the end of the request. */
        result = KW_UPD_R_RETURNED;
        if (waits == 1u) {              /* no BL1 has recorded the trial. An image that is refused here was tried all the same */
            const struct kw_partition *p = kw_part_find(waiting);

            r = slot_open(p, PAYLOAD_AT);
            if (r == KW_OK)
                r = set_word(p, WORD_TRIED, v[waiting].s.hdr_crc);
            if (r != KW_OK)
                return r;
        }
    } else if (info->fw_how == KW_BOOT_HOW_LAST_RESORT || info->bl1_how == KW_BOOT_HOW_LAST_RESORT) {
        result = KW_UPD_R_LAST_RESORT;
    }
    upd.result = (uint8_t)result;
    upd.ready = 1;
    return KW_OK;
}

int kw_update_init(void)
{
    int r = kw_mutex_lock(&lock, KW_FOREVER);

    return r != KW_OK ? r : leave(upd.ready ? KW_OK : look_at_start());
}

enum kw_update_result kw_update_result(void)
{
    return (enum kw_update_result)upd.result;
}
KW_EXPORT_HEADER(boot, "kw/update.h");
KW_EXPORT_RULE(boot, "const " KW_EXPORT_CODES
               " KW_UPDATE_BL1 KW_UPDATE_FIRMWARE KW_UPDATE_F_DOWNGRADE KW_UPDATE_F_FORCE KW_UPDATE_F_CONFIRMED "
               "KW_UPD_EMPTY KW_UPD_INVALID KW_UPD_NEW KW_UPD_PENDING KW_UPD_TRIED KW_UPD_CONFIRMED KW_UPD_R_NONE "
               "KW_UPD_R_TRIAL KW_UPD_R_LAST_RESORT KW_UPD_R_RETURNED");
KW_EXPORT(boot, kw_update_result);

int kw_update_slot(uint32_t slot, struct kw_update_slot *out)
{
    struct view v;
    int r;

    if (slot - 1u > 3u || out == NULL)
        return KW_EINVAL;
    r = enter();
    if (r != KW_OK)
        return r;
    r = look(slot, &v);
    if (r == KW_OK)
        *out = v.s;
    return leave(r);
}
KW_EXPORT(boot, kw_update_slot);

/* ---- writer ---- */
static int choose(uint32_t type, uint32_t flags, uint32_t *target)
{
    uint32_t a = type == KW_UPDATE_BL1 ? 1u : 3u, run = running(type), slot;
    struct view v[5];
    int r;

    if ((flags & KW_UPDATE_F_CONFIRMED) &&
        (!KW_CFG_BOOT_NO_RETAINED_RAM || (type == KW_UPDATE_FIRMWARE && behind_bl1()) || (flags & KW_UPDATE_F_DOWNGRADE)))
        return KW_EPERM;
    r = scan(v);
    if (r != KW_OK)
        return r;
    if (v[a].s.slot == 0u || v[a + 1u].s.slot == 0u)
        return KW_ENODEV;
    if (run != 0u) {
        if (v[run].s.state != KW_UPD_CONFIRMED && !(flags & KW_UPDATE_F_FORCE))
            return KW_EPERM;
        slot = other(run);
    } else {
        slot = a + 1u;
        if (v[a].keep != v[slot].keep ? !v[a].keep : v[a].s.version < v[slot].s.version)
            slot = a;
    }
    r = expendable(v, slot);
    if (r != KW_OK)
        return r;
    if (pending(v) & (type == KW_UPDATE_BL1 ? 0x18u : 0x06u))
        return KW_EBUSY;
    *target = slot;
    return writable(slot);
}

int kw_update_begin(struct kw_update *u, uint32_t type, uint32_t flags)
{
    uint32_t slot = 0;
    int r;

    if (u == NULL || type - 1u > 1u ||
        (flags & ~(KW_UPDATE_F_DOWNGRADE | KW_UPDATE_F_FORCE | KW_UPDATE_F_CONFIRMED)) != 0u)
        return KW_EINVAL;
    r = enter();
    if (r != KW_OK)
        return r;
    if (upd.writer != NULL)
        return leave(KW_EBUSY);
    r = choose(type, flags, &slot);
    if (r == KW_OK) {
        *u = (struct kw_update){ .part = kw_part_find(slot), .flags = flags, .slot = (uint8_t)slot, .type = (uint8_t)type };
        upd.writer = u;
        upd.target = (uint8_t)slot;
    }
    return leave(r);
}

/* The first block of the file is there. KW_OK: the image is good for this device, and its slot is empty now. */
static int accept_head(struct kw_update *u)
{
    uint32_t i, least, slot, room = room_of(u->slot) - PAYLOAD_AT, partner = u->type == KW_UPDATE_BL1 ? 3u : 1u;
    const struct kw_boot_info *info = kw_boot_info();
    struct view v, w[5];
    int r;

    memset(&v, 0, sizeof v);
    memcpy(u->head, u->buf, sizeof u->head);
    memcpy(upd.block.b, u->buf, sizeof u->head);
    u->reject = (uint8_t)check_head(u->slot, &v);
    if (u->reject == BAD_RANGE && (v.s.payload_size > room || ROUND_UP(v.s.payload_size, BLOCK) +
                                   ROUND_UP((uint32_t)upd.block.head.sig_size, BLOCK) > room))
        return KW_ENOSPC;
    if (u->reject == BAD_ROLLBACK)
        return KW_EVERSION;
    if (u->reject != 0u)
        return KW_ENOEXEC;
    least = u->type == KW_UPDATE_BL1 ? info->bl1_version : upd.fw_version;
    if (v.s.version <= least && !(u->flags & KW_UPDATE_F_DOWNGRADE))
        return KW_EVERSION;
    /* An erased state record must not read as one of the words: such an image would start without a trial. */
    for (i = WORD_CONFIRM; i <= WORD_TRIED; i++) {
        if ((v.s.hdr_crc ^ marks[i]) + 1u < 2u) {           /* 0 or 0xFFFFFFFF */
            u->reject = BAD_HDR_CRC;
            return KW_ENOEXEC;
        }
    }
    /* Both BL1 copies must be able to start both firmware copies, or one slot that decays stops the device. */
    r = scan(w);
    if (r != KW_OK)
        return r;
    for (slot = partner; slot <= partner + 1u; slot++)
        if (w[slot].s.state >= KW_UPD_NEW &&
            (u->type == KW_UPDATE_BL1 ? v.s.version < w[slot].min_bl1 : w[slot].s.version < v.min_bl1))
            return KW_EVERSION;
    u->total = v.total;
    return clear_slot(u->part, v.total);
}

static int take(struct kw_update *u, const uint8_t *data, uint32_t len)
{
    uint32_t n;
    int r = KW_OK;

    for (; len != 0u && r == KW_OK; data += n, len -= n) {
        /* The rest of the file has to fit into what its header has announced. */
        if (!KW_GUARD_CHECK(UPDATE_PIECE, u->pos < BLOCK || kw_span_ok(u->pos, len, u->total)))
            return KW_EINVAL;
        n = BLOCK - u->pos % BLOCK;
        if (n > len)
            n = len;
        memcpy(u->buf + u->pos % BLOCK, data, n);
        u->pos += n;
        if (u->pos == BLOCK)
            r = accept_head(u);
        else if (u->pos > PAYLOAD_AT && u->pos % BLOCK == 0u)   /* what lies between header and payload is dropped */
            r = slot_write(u->part, u->pos - BLOCK, u->buf, BLOCK);
    }
    return r;
}

int kw_update_write(struct kw_update *u, const void *data, uint32_t len)
{
    int r = enter();

    if (r != KW_OK)
        return r;
    if (u == NULL || upd.writer != u)
        return leave(KW_EINVAL);
    r = guard_open(upd.target);
    if (r == KW_OK)
        r = take(u, data, len);
    if (r != KW_OK)
        upd.writer = NULL;
    return leave(r);
}

int kw_update_finish(struct kw_update *u)
{
    int r = enter();

    if (r != KW_OK)
        return r;
    if (u == NULL || upd.writer != u)
        return leave(KW_EINVAL);
    upd.writer = NULL;
    r = u->total == 0u || u->pos != u->total ? KW_EINVAL : guard_open(upd.target);
    if (r == KW_OK)
        r = seal(u->part, u->head, (u->flags & KW_UPDATE_F_CONFIRMED) ? WORD_CONFIRM : can_try(u->slot) ? WORD_TRIAL : WORDS);
    return leave(r);
}

void kw_update_abort(struct kw_update *u)
{
    if (enter() != KW_OK)
        return;
    if (u == NULL || upd.writer == u)
        upd.writer = NULL;
    (void)leave(KW_OK);
}

/* ---- trial, confirmation, revocation ---- */
static int prepare_trial(uint32_t slot)
{
    const struct kw_partition *p = kw_part_find(slot);
    struct view v[5];
    int r = scan(v);

    if (r != KW_OK)
        return r;
    if (p == NULL)
        return KW_ENODEV;
    if (v[slot].s.state < KW_UPD_NEW)
        return KW_ENOENT;
    if (v[slot].s.running || v[slot].s.state > KW_UPD_PENDING || !can_try(slot))
        return KW_EPERM;
    if (pending(v) & ~(1u << slot))
        return KW_EBUSY;
    r = slot_open(p, PAYLOAD_AT);
    if (r == KW_OK && v[slot].s.state == KW_UPD_NEW)    /* reject: it may have had its trial, and the record of that is lost */
        r = v[slot].s.reject != 0u ? KW_EIO : set_word(p, WORD_TRIAL, v[slot].s.hdr_crc);
    return r;
}

int kw_update_trial(uint32_t slot, uint32_t wdt_s)
{
    int r;

    if (slot - 1u > 3u || wdt_s > 255u)
        return KW_EINVAL;
    r = enter();
    if (r != KW_OK)
        return r;
    r = upd.writer != NULL ? KW_EBUSY : prepare_trial(slot);
    if (r != KW_OK)
        return leave(r);
    (void)kw_boot_request((slot <= 2u ? KW_BOOT_REQ_TRY_BL1(slot) : KW_BOOT_REQ_TRY_FW(slot)) | KW_BOOT_REQ_WDT(wdt_s) |
                          KW_BOOT_REQ_TRIAL_SENT, KW_BOOT_REQ_LOADER_BITS);
    guard_close();
    kw_boot_reset();                    /* the lock stays held: nobody writes to a slot any more */
}

static int revoke(uint32_t slot)
{
    const struct kw_partition *p = kw_part_find(slot);
    int r = slot_open(p, PAYLOAD_AT);

    return r == KW_OK ? wipe(p) : r;
}

static int confirm(void)
{
    struct view v[5];
    uint32_t type;
    int r = scan(v), result = KW_OK, ended = 1;

    /* Nothing is written before both slots are known to take their word. */
    for (type = KW_UPDATE_BL1; type <= KW_UPDATE_FIRMWARE && r == KW_OK; type++) {
        const struct kw_update_slot *s = &v[running(type)].s;           /* number 0: from no slot of this board */
        const struct kw_partition *p = kw_part_find(s->slot);

        if (s->slot != 0u && s->state < KW_UPD_NEW)
            r = KW_EIO;
        else if (s->slot != 0u && s->state != KW_UPD_CONFIRMED && !(p->flags & KW_PART_RO))
            r = slot_open(p, PAYLOAD_AT);
    }
    if (r != KW_OK)
        return r;
    /* The BL1 first: cut in between, the confirmed BL1 starts this firmware again. A confirmed firmware beside a BL1 that is not
     * could make the ROM pass the BL1 over for ever. */
    for (type = KW_UPDATE_BL1; type <= KW_UPDATE_FIRMWARE; type++) {
        struct kw_update_slot *s = &v[running(type)].s;

        if (s->slot != 0u && s->state != KW_UPD_CONFIRMED) {
            /* What was confirmed before this start, or may have been, displaces nothing, whatever `how` says: a loader may have failed
             * to read the record that one time, and then the better image beside it is the one to keep. */
            if (s->reject == 0u && how(type) != KW_BOOT_HOW_CONFIRMED)
                upd.tidy |= (uint8_t)type;
            r = guard_open(s->slot);
            if (r == KW_OK)
                r = set_word(kw_part_find(s->slot), WORD_CONFIRM, s->hdr_crc);
            if (r == KW_OK)
                s->state = KW_UPD_CONFIRMED;
            else if (r == KW_EPERM && type == KW_UPDATE_BL1)
                result = r;
            else
                return r;
        }
        if (how(type) == KW_BOOT_HOW_TRIAL && s->state != KW_UPD_CONFIRMED)
            ended = 0;
    }
    (void)kw_boot_request(0, KW_BOOT_REQ_TRIAL_SENT);
    if (ended)
        kw_boot_trial_end();
    for (type = KW_UPDATE_BL1; type <= KW_UPDATE_FIRMWARE; type++) {
        uint32_t slot = running(type);
        const struct kw_update_slot *s = &v[slot].s, *partner = &v[other(slot)].s;

        if (s->state != KW_UPD_CONFIRMED)
            continue;
#if KW_CFG_BOOT_ROLLBACK
        if (s->rollback > kw_soc_rollback_get(type)) {
            r = kw_soc_rollback_raise(type, s->rollback);
            if (r != KW_OK)
                return r;
        }
#endif
        /* After a downgrade the other image is still confirmed and would win: a higher one, or an equal one in the lower slot. Only
         * in the start that confirms, once: a confirmed image may run because a loader could not read its better partner that one
         * time, and what an updater installs behind the confirmation is meant to stay. The same image is the copy of
         * kw_update_mirror_bl1(). */
        if ((upd.tidy & type) != 0u && partner->state == KW_UPD_CONFIRMED &&
            (partner->version > s->version || (partner->version == s->version && partner->slot < s->slot)) &&
            partner->hdr_crc != s->hdr_crc) {
            r = revoke(partner->slot);
            if (r != KW_OK)
                return r;
        }
    }
    if (result == KW_OK)
        upd.tidy = 0;
    return result;
}

int kw_update_confirm(void)
{
    int r = enter();

    return r != KW_OK ? r : leave(confirm());
}
KW_EXPORT(boot, kw_update_confirm);

int kw_update_revoke(uint32_t slot)
{
    struct view v[5];
    int r;

    if (slot - 1u > 3u)
        return KW_EINVAL;
    r = enter();
    if (r != KW_OK)
        return r;
    r = upd.writer != NULL ? KW_EBUSY : scan(v);
    if (r == KW_OK)
        r = v[slot].s.slot == 0u ? KW_ENODEV : v[slot].s.running ? KW_EPERM : expendable(v, slot);
    if (r == KW_OK)
        r = revoke(slot);
    return leave(r);
}

static int mirror(void)
{
    uint32_t run = running(KW_UPDATE_BL1), slot = other(run), off;
    const struct kw_partition *from = kw_part_find(run), *to = kw_part_find(slot);
    uint8_t head[sizeof(struct image_head)];
    struct view v[5];
    int r = scan(v);

    if (r != KW_OK)
        return r;
    if (v[run].s.state != KW_UPD_CONFIRMED)
        return KW_EPERM;
    if (v[slot].s.state == KW_UPD_CONFIRMED && v[slot].s.hdr_crc == v[run].s.hdr_crc)
        return KW_OK;
    r = writable(slot);
    if (r == KW_OK)
        r = slot_read(from, 0);
    if (r != KW_OK)
        return r;
    memcpy(head, upd.block.b, sizeof head);
    /* The BL1 in the other slot may be the last good one: it stays if the source has decayed since it was loaded. */
    r = check_payload(from, head);
    if (r == KW_OK)
        r = clear_slot(to, v[run].total);
    for (off = PAYLOAD_AT; off < v[run].total && r == KW_OK; off += BLOCK) {
        r = slot_read(from, off);
        if (r == KW_OK)
            r = slot_write(to, off, upd.block.b, BLOCK);
    }
    return r == KW_OK ? seal(to, head, WORD_CONFIRM) : r;
}

int kw_update_mirror_bl1(void)
{
    int r = enter();

    return r != KW_OK ? r : leave(upd.writer != NULL ? KW_EBUSY : mirror());
}

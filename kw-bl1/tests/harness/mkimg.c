/* kw-bl1 host tests: storage and images, written from the boot contract (sections 2 and 3) and not from the sources: offsets
 * are numbers here, the CRC is computed bit by bit, the places of the slots are the contract's table.
 * kw-bl1 호스트 테스트용 저장장치와 이미지를 소스와 독립적으로 부팅 규약 2절과 3절에 따라 작성했다. 오프셋은 여기서 숫자로
 * 두고 CRC는 비트별로 계산하며 slot 위치는 규약의 표를 따른다. */
#include "host.h"

static uint8_t boot_area[2][0x80000], user_area[0x200000], nor_flash[0x100000], saved[0x200000];
uint32_t storage_medium;

uint32_t le32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

uint32_t crc(const void *data, uint32_t n)
{
    const uint8_t *p = data;
    uint32_t c = 0xFFFFFFFFu;
    int i;

    while (n--)
        for (c ^= *p++, i = 0; i < 8; i++)
            c = c & 1u ? c >> 1 ^ 0xEDB88320u : c >> 1;
    return ~c;
}

/* ---- places: contract 3 ----
 * 위치(규약 3) */
static const uint32_t place[4][5] = {   /* [medium][slot]; medium 1: offset in the boot area of the copy
                                         * [매체][slot]. 매체 1은 복사본이 있는 부팅 영역 안의 오프셋이다. */
    { 0, 0, 0, 0, 0 }, { 0, 0, 0, 0x10000, 0x10000 },
    { 0, 0x100000, 0x110000, 0x120000, 0x190000 }, { 0, 0, 0x10000, 0x20000, 0x90000 }
};

static uint8_t *medium_ptr(uint32_t medium, uint32_t area, uint32_t *size)
{
    *size = medium == 1 && area ? sizeof(boot_area[0]) : medium == 3 ? sizeof(nor_flash) : sizeof(user_area);
    return medium == 1 && area ? boot_area[area - 1] : medium == 3 ? nor_flash : user_area;
}

uint8_t *slot_ptr(uint32_t medium, uint32_t slot)
{
    uint32_t size;

    return medium_ptr(medium, medium == 1 ? 2 - (slot & 1u) : 0, &size) + place[medium][slot];
}

/* Slot 3 or 4 that holds this place, 0 = none; *in = offset inside the slot.
 * 이 위치를 포함하는 slot 3 또는 4의 번호다. 0이면 없다. *in은 slot 내부의 오프셋이다. */
static uint32_t slot_at(uint32_t medium, uint32_t area, uint32_t off, uint32_t *in)
{
    uint32_t s;

    for (s = 3; s < 5; s++)
        if ((medium != 1 || area == 2 - (s & 1u)) && off - place[medium][s] < 0x70000u) {
            *in = off - place[medium][s];
            return s;
        }
    return 0;
}

const uint8_t *storage_read(uint32_t medium, uint32_t area, uint32_t off)
{
    uint32_t in = 0, size, slot = slot_at(medium, area, off, &in);
    uint8_t *p = medium_ptr(medium, area, &size);
    static uint32_t header_of;                  /* NOR: the slot whose header block was the read before this one; 0 = another block
                                                 * NOR에서 이번 읽기 바로 전에 헤더 블록을 읽은 slot이다. 0이면 다른
                                                 * 블록이었다. */
    uint32_t partner = medium == 3 && header_of ? place[3][header_of] ^ 0x80000u : 0xFFFFFFFFu;

    storage_medium = medium;
    header_of = 0;
    if (off == partner)
        return p + off;
    header_of = medium == 3 && slot && !in ? slot : 0;
    if (!slot || (only_slot && slot != only_slot && in >= 1024))
        forbidden("read outside the firmware slots: medium, area, offset", medium, area, off);
    ev_add(EV_READ, slot, in / 512);
    return p + (off & (size - 1));
}

/* The one thing BL1 may write (contract 4.2): the next tried word of slot 3 or 4, bound to the header of that slot.
 * BL1이 쓸 수 있는 유일한 값은 slot 3 또는 4의 헤더에 연결된 다음 시도 표시 워드다(규약 4.2). */
uint8_t *storage_write(uint32_t medium, uint32_t area, uint32_t off, const uint8_t *data, uint32_t len)
{
    uint32_t in = 0, i, at, size, slot = slot_at(medium, area, off, &in), changed = 0;
    uint8_t *p = medium_ptr(medium, area, &size) + (off & (size - 1)), *base;

    storage_medium = medium;
    ev_add(EV_WRITE, slot, in / 512);
    if (!slot || in / 512 != 1 || (in + len - 1) / 512 != 1)
        forbidden("write outside a state record: medium, area, offset", medium, area, off);
    base = slot_ptr(medium, slot);
    for (i = 0; i < len; i += 4) {
        if (!memcmp(p + i, data + i, 4))
            continue;
        at = in - 512 + i;
        changed++;
        if ((at != 32 && at != 48 && at != 64 && at != 80) || le32(data + i) != (le32(base + 124) ^ 0x44495254u))
            forbidden("not a tried word of the state record: slot, value, offset", slot, le32(data + i), at);
    }
    if (changed > 1)
        forbidden("more than one word changed by one write: slot, words", slot, changed, 0);
    return p;
}

static uint8_t *whole(uint32_t medium, uint32_t *size)          /* everything a medium holds; layout 1: both boot areas
                                                                 * 매체의 전체 내용이다. 배치 1에서는 두 부팅 영역을 모두
                                                                 * 포함한다. */
{
    *size = medium == 1 ? sizeof(boot_area) : medium == 2 ? sizeof(user_area) : sizeof(nor_flash);
    return medium == 1 ? (uint8_t *)boot_area : medium == 2 ? user_area : nor_flash;
}

void storage_save(uint32_t medium)
{
    uint32_t size;
    const uint8_t *p = whole(medium, &size);

    memcpy(saved, p, size);
}

uint32_t storage_changed(uint32_t medium, uint32_t slot, uint32_t from, uint32_t to, uint32_t *outside)
{
    uint32_t i, k, size, inside = 0, base = storage_offset(medium, slot);
    const uint8_t *p = whole(medium, &size);

    *outside = 0;
    for (i = 0; i < size; i += 512)
        for (k = i; memcmp(p + i, saved + i, 512) && k < i + 512; k++)
            if (p[k] != saved[k] && k - base >= from && k - base < to)
                inside++;
            else if (p[k] != saved[k])
                ++*outside;
    return inside;
}

uint32_t storage_offset(uint32_t medium, uint32_t slot)
{
    return (medium == 1 && slot == 4 ? 0x80000u : 0u) + place[medium][slot];
}

/* ---- images: contract 2 ----
 * 이미지(규약 2) */
struct img good_image(uint32_t version)
{
    return (struct img){ .version = version, .size = 700, .load = KW_DT_CODE_RAM_BASE, .entry = KW_DT_CODE_RAM_BASE,
                         .chip = KW_DT_CHIP_ID, .board = board_id() };
}

void put_image(uint32_t medium, uint32_t slot, const struct img *im)
{
    uint8_t *p = slot_ptr(medium, slot), *q = p + 0x1000;
    uint32_t i, padded = (im->size + 511u) & ~511u;

    memset(p, 0xFF, 0x1000);
    memset(q, 0, padded);
    memset(p, 0, 128);
    for (i = 0; i < im->size; i++)
        q[i] = (uint8_t)(i * 7u + (i >> 8) + im->version * 31u + slot);
    for (i = 0; i < im->sig_size; i++)
        q[padded + i] = (uint8_t)(0x80u + i);
    put32(p, 0x474D494Bu);
    p[4] = 1;                                   /* hdr_version / hdr_version 필드 */
    p[5] = 2;                                   /* firmware / 펌웨어 */
    p[6] = KW_DT_CPU_KIND;
    p[7] = 1;                                   /* n_ids / n_ids 필드 */
    put32(p + 12, im->size);
    put32(p + 16, im->load);
    put32(p + 20, im->entry);
    put32(p + 24, im->version);
    p[38] = (uint8_t)im->sig_size;
    p[39] = (uint8_t)(im->sig_size >> 8);
    put32(p + 44, crc(q, im->size));
    put32(p + 48, im->chip | im->board << 16);
    reseal(p);
    set_state(p, im->confirmed, im->trial, im->tried);
    if (medium == 3)
        nor_tool_wrote((uint32_t)(p - nor_flash), 0x1000);
}

void put_trial_pair(uint32_t medium, uint32_t slot, int tried)
{
    struct img old = good_image(1), new = good_image(2);

    old.confirmed = 1;
    new.trial = 1;
    new.tried = tried;
    put_image(medium, 7 - slot, &old);
    put_image(medium, slot, &new);
}

void put_confirmed_pair(uint32_t medium)
{
    struct img newer = good_image(5), older = good_image(4);

    newer.confirmed = older.confirmed = 1;
    newer.size = older.size = 1500;
    put_image(medium, 3, &newer);
    put_image(medium, 4, &older);
}

void reseal(uint8_t *slot)
{
    put32(slot + 124, crc(slot, 124));
}

void set_state(uint8_t *slot, int confirmed, int trial, int tried)
{
    uint32_t h = le32(slot + 124);
    int i;

    memset(slot + 512, 0xFF, 512);
    if (confirmed)
        put32(slot + 512, h ^ 0x4B4F4B4Fu);
    if (trial)
        put32(slot + 512 + 16, h ^ 0x4C495254u);
    for (i = 0; i < tried; i++)
        put32(slot + 512 + 32 + 16 * i, h ^ 0x44495254u);
}

uint32_t tried_words(uint32_t medium, uint32_t slot)
{
    const uint8_t *p = slot_ptr(medium, slot);
    uint32_t i, n = 0;

    for (i = 0; i < 4; i++)
        n += le32(p + 512 + 32 + 16 * i) == (le32(p + 124) ^ 0x44495254u);
    return n;
}

void erase_slot(uint32_t medium, uint32_t slot)
{
    uint8_t *p = slot_ptr(medium, slot);

    memset(p, 0xFF, 0x1000);
    if (medium == 3)
        nor_tool_wrote((uint32_t)(p - nor_flash), 0x1000);
}

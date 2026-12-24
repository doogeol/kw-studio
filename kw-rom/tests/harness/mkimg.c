/* Host tests: image files, written byte by byte from the tables of contract 2.1 and 2.2. Nothing of the ROM's own
 * structures is used: a field at a wrong offset in rom.h must show up as an image that does not start. */
#include "harness.h"
#include "mkimg.h"

uint32_t get32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

uint32_t t_crc32(const void *p, uint32_t len)
{
    const uint8_t *b = p;
    uint32_t c = 0xFFFFFFFFu, k;

    while (len--)
        for (c ^= *b++, k = 0; k < 8; k++)
            c = c >> 1 ^ (c & 1u ? 0xEDB88320u : 0u);
    return ~c;
}

static uint32_t round512(uint32_t n)
{
    return (n + 511u) / 512u * 512u;
}

void img_init(struct img *i, uint32_t slot, uint32_t version)
{
    static const uint32_t place[5] = { 0x4000, 0x8000, 0x8C00, 0x1000, 0x2C00 };    /* from the base of code RAM */

    memset(i, 0, sizeof(*i));
    i->magic = 0x474D494Bu;
    i->hdr_version = 1;
    i->type = slot - 1u < 2u ? 1 : 2;
    while (!(KW_DT_CPU_ACCEPT >> i->cpu & 1u))        /* the first CPU kind the chip accepts */
        i->cpu++;
    i->n_ids = 1;
    i->size = 1500 + 4 * slot;                          /* three blocks, the last one not full */
    i->load = i->entry = KW_DT_CODE_RAM_BASE + place[slot];
    i->version = version;
    i->ids[0] = KW_DT_CHIP_ID;
}

uint32_t img_len(const struct img *i)
{
    return 0x1000u + round512(i->size) + round512(i->sig_size);
}

uint32_t img_build(uint8_t *f, const struct img *i)
{
    uint8_t *p = f + 0x1000;
    uint32_t n, crc;

    memset(f, 0xFF, 0x1000);
    memset(p, 0, round512(i->size));
    for (n = 0; n < i->size; n++)
        p[n] = (uint8_t)(n * 7u + (n >> 8) + i->version + i->load / 256u + i->type);
    if (i->size >= 8) {
        put32(p, KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE - 4096u);        /* stack pointer, first instruction */
        put32(p + 4, (i->load + 8u) | 1u);
    }
    for (n = 0; n < round512(i->sig_size); n++)
        p[round512(i->size) + n] = (uint8_t)(n < i->sig_size ? n * 3u + 1u : 0u);

    memset(f, 0, 48);
    memset(f + 80, i->reserved, 44);
    put32(f + 0, i->magic);
    f[4] = i->hdr_version;
    f[5] = i->type;
    f[6] = i->cpu;
    f[7] = i->n_ids;
    put16(f + 8, i->flags_opt);
    put16(f + 10, i->flags_req);
    put32(f + 12, i->claim ? i->claim : i->size);
    put32(f + 16, i->load);
    put32(f + 20, i->entry);
    put32(f + 24, i->version);
    put32(f + 28, i->rollback);
    put32(f + 32, i->min_bl1);
    put16(f + 36, i->min_rom);
    put16(f + 38, i->sig_size);
    put32(f + 40, i->stamp);
    put32(f + 44, t_crc32(p, i->size));
    for (n = 0; n < 8; n++)
        put32(f + 48 + 4 * n, i->ids[n]);
    crc = t_crc32(f, 124);
    put32(f + 124, crc ^ i->hdr_crc_xor);
    if (i->confirmed)
        put32(f + 0x200, crc ^ 0x4B4F4B4Fu ^ i->state_xor);
    if (i->bad_payload)
        p[i->size / 2] ^= 0x10;
    return crc;
}

uint32_t img_put(uint32_t medium, uint32_t slot, const struct img *i)
{
    return img_build(slot_at(medium, slot), i);
}

void put(uint32_t medium, uint32_t slot, uint32_t version, int confirmed)
{
    struct img i;

    img_init(&i, slot, version);
    i.confirmed = confirmed;
    img_put(medium, slot, &i);
}

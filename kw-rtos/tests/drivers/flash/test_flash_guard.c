/* The guards of driver spi_nor, one by one (kw/guard.h): the capacity from two sources, the entry checks of the array, of the
 * security registers and of the commands of the user, the unlocking of a security register, the last check of every command
 * with an address, and what happens when memory is corrupt. A chip drops the address bits that it does not need, so the address
 * is judged with all its 32 bits (spi_mem_tap.h) and in the chip. What is right is computed here with 64-bit numbers.
 *
 * The test runs again without each layer (nor_ranges.cmake): it has to notice, and nothing forbidden may get through. */
#include "kw_stub_kernel.h"
#include "kw_sweep.h"
#include "nor_world.h"
#include "spi_mem_tap.h"
#define kw_spi_mem_owner spi_mem_tap_owner
#ifdef FLASH_DEFECT                                 /* a negative control: the copy with a planted defect (nor_ranges.cmake) */
#include "spi_nor_defect.c"
#else
#include "../../../drivers/flash/spi_nor.c"         /* nor_issue() cannot be reached through an entry that holds */
#endif
#undef kw_spi_mem_owner

KW_SWEEP_MAIN

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 40) printf("FAIL %s:%d %s   [%s: %s]\n", __FILE__, __LINE__, #c, \
        nor_hw.p->name, kw_sim_last_violation()); } } while (0)
#define WHOLE ((KW_GUARD_MUT) == 0u)                /* no layer is missing */

#define MOST 4096u                                  /* a longer read or write that is allowed would only take time */
static uint8_t should[NOR_ARRAY], data[MOST], back[MOST], sec_should[sizeof nor_hw.sec];
static struct kw_sweep_medium medium = { nor_array, should, 0, &nor_hw.cycles, 0, 0 };

static struct kw_guard_trip trip(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    return t;
}
static void forget(void)                            /* as after a reset */
{
#if KW_CFG_STORAGE_GUARD_LATCH
    memset(&kw_guard_record, 0, sizeof kw_guard_record);
#endif
}

/* A chip of this part with a pattern in it; the device is not started. */
static void fitted(uint32_t part)
{
    uint32_t i;

    nor_world_keep(&kw_dev_spi0, part);
    nor_hw.t_pp = nor_hw.t_4k = nor_hw.t_64k = nor_hw.t_chip = 50;
    for (i = 0; i < sizeof data; i++)
        data[i] = (uint8_t)(i * 31u + 5u);
    spi_mem_tap_size = nor_hw.size;
    medium.bytes = nor_hw.size;
    forget();
    memset(kw_guard_seen, 0, sizeof kw_guard_seen);
}
static void fresh(const char *part)
{
    uint32_t i;

    fitted(nor_chip_find(part));
    for (i = 0; i < nor_hw.size; i++)
        nor_array[i] = (uint8_t)(i * 7u + (i >> 8) + (i >> 16));
    CHECK(nor_start_() == KW_OK && nor_priv.size == nor_hw.size);
    kw_sweep_begin(&medium);
    memcpy(sec_should, nor_hw.sec, sizeof sec_should);
}
static int open_sec(uint32_t reg) { return kw_flash_sec_unlock(&nor, reg, KW_FLASH_SEC_KEY(reg)); }

/* ---- the capacity --------------------------------------------------------------------------------------- */
#if KW_CFG_SPI_NOR_SFDP
static struct kw_flash_info info(void)
{
    struct kw_flash_info fi;

    memset(&fi, 0xEE, sizeof fi);
    CHECK(kw_flash_info(&nor, &fi) == KW_OK);
    return fi;
}

/* A table whose size field holds this number: bits less one, or 2^31 + the power of two. */
static uint8_t table[64];
static void table_says(uint32_t density, uint32_t opcode)
{
    static const uint8_t head[16] = { 'S', 'F', 'D', 'P', 6, 1, 0, 0xFF, 0x00, 6, 1, 16, 0x30, 0, 0, 0xFF };
    uint32_t i;

    memset(table, 0xFF, sizeof table);
    memcpy(table, head, sizeof head);
    table[0x30] = 0xE5;
    table[0x31] = (uint8_t)opcode;
    for (i = 0; i < 4u; i++)
        table[0x34 + i] = (uint8_t)(density >> (8u * i));
    nor_hw.sfdp = table;
}

/* The device works with `size` bytes and is not written, by nobody and nothing. */
static void read_only_at(uint32_t size)
{
    struct kw_flash_range r = { 0u, size };
    struct kw_flash_prot q = { { 0u, 1u }, { 0u, 0u }, 0, 0, 0, 0 };
    struct kw_flash_cmd c = { .opcode = 0x20, .addr_len = 3u, .flags = KW_FLASH_CMD_WREN };
    struct kw_storage_geometry g;
    uint32_t writes = nor_hw.writes, wren = nor_hw.count[0x06], cycles;
    int known = info().part != 0u;
    uint8_t v;

    nor_conf.user_ops = 0x20u;
    CHECK(info().size == size && (info().caps & KW_FLASH_CAP_SIZE_DOUBT) != 0u);
    CHECK(kw_flash_geometry(&nor, &g) == KW_OK && g.count == size && (g.flags & KW_STORAGE_F_READ_ONLY) != 0u);
    CHECK(kw_flash_read(&nor, size - 4u, back, 4u) == KW_OK && kw_flash_read(&nor, 0u, back, 4u) == KW_OK);
    cycles = nor_hw.cycles;
    CHECK(kw_flash_read(&nor, size, back, 1u) == KW_EINVAL && kw_flash_read(&nor, size - 1u, back, 2u) == KW_EINVAL);
    CHECK(kw_flash_write(&nor, 0u, data, 4u) == KW_EPERM && kw_flash_erase(&nor, 0u, 4096u) == KW_EPERM);
    CHECK(kw_flash_protect(&nor, &r, KW_FLASH_PROT_STORED) == KW_EPERM && open_sec(0u) == KW_EPERM);
    CHECK(kw_flash_seal(&nor, KW_FLASH_SEAL_SEC(0), KW_FLASH_SEAL_KEY(KW_FLASH_SEAL_SEC(0))) == KW_EPERM);
    CHECK(kw_flash_protection(&nor, &q) == KW_ENOTSUP && kw_flash_cmd(&nor, &c) == (known ? KW_EPERM : KW_ENOTSUP));
    c.flags = 0u;                                   /* a write enable may be left over */
    CHECK(kw_flash_cmd(&nor, &c) == (known ? KW_EPERM : KW_ENOTSUP));
    CHECK(kw_flash_sreg(&nor, 3u, 0x6020u, &v) == KW_EPERM && kw_flash_sreg(&nor, 1u | KW_FLASH_SREG_VOLATILE, 0x0404u, &v) == KW_EPERM);
    CHECK(nor_hw.cycles == cycles && nor_hw.writes == writes && nor_hw.count[0x06] == wren);
}

/* The ID says one thing, the chip another: a chip that was relabelled, or one that this ID has never meant. */
static void test_capacity(uint32_t i)
{
    static const uint32_t nonsense[] = { 0u, 0xFFFFFFFFu, 0x017FFFFFu, 0x0003FFFFu };       /* 1 byte, no number, 3 MiB, 32 KiB */
    const uint32_t protect[2] = { 0u, 0x200000u };
    uint32_t size, k;

    fitted(i);
    size = nor_hw.size;
    CHECK(nor_start_() == KW_OK && info().size == size && (info().caps & KW_FLASH_CAP_SIZE_DOUBT) == 0u && nor_hw.count[0x5A] == 2u);
    CHECK(kw_flash_erase(&nor, size - 4096u, 4096u) == KW_OK && kw_flash_write(&nor, size - 4u, data, 4u) == KW_OK);
    /* The same device after a sleep, with another chip in its place, and back again. */
    nor_hw.size = size / 2u;
    CHECK(nor_start_() == KW_OK);
    read_only_at(size / 2u);
    nor_hw.size = size;
    CHECK(nor_start_() == KW_OK && info().size == size && (info().caps & KW_FLASH_CAP_SIZE_DOUBT) == 0u && kw_flash_write(&nor, size - 8u, data, 4u) == KW_OK);
    CHECK(nor_hw.violations == 0u);

    fitted(i);                                      /* smaller than its ID; the node asks for a protected range */
    nor_hw.size = size / 2u;
    nor_conf.size = size;
    nor_conf.protect = protect;
    nor_conf.n_protect = 2u;
    CHECK(nor_start_() == KW_OK);
    read_only_at(size / 2u);
    CHECK(nor_hw.violations == 0u);
    if (size < NOR_ARRAY) {                         /* larger */
        fitted(i);
        nor_hw.size = 2u * size;
        nor_conf.size = 2u * size;
        CHECK(nor_start_() == KW_OK);
        read_only_at(size);
        nor_conf.size = 4u * size;                  /* neither of them says that */
        CHECK(nor_start_() == KW_EINVAL && nor_hw.violations == 0u);
    }
    for (k = 0; k < sizeof nonsense / sizeof nonsense[0]; k++) {
        fitted(i);
        table_says(nonsense[k], 0x20);
        CHECK(nor_start_() == KW_OK);
        read_only_at(size);
        nor_conf.size = 2u * size;
        CHECK(nor_start_() == KW_EINVAL);
    }
    fitted(i);                                      /* the pointer to the table leaves the 24 bits: as if there were none */
    table_says(size * 4u - 1u, 0x20);
    table[12] = table[13] = table[14] = 0xFF;
    CHECK(nor_start_() == KW_OK && (info().caps & KW_FLASH_CAP_SIZE_DOUBT) == 0u && nor_hw.count[0x5A] == 1u);
    memset(table, 0xFF, sizeof table);              /* and none at all */
    CHECK(nor_start_() == KW_OK && info().size == size && (info().caps & KW_FLASH_CAP_SIZE_DOUBT) == 0u);
    CHECK(nor_hw.violations == 0u && kw_guard_seen[KW_GUARD_NOR_L4] == 0u);
    kw_sim_violations = 0;
}

static void test_capacity_unknown(void)
{
    static const struct { uint32_t node; int r; } alone[] = {
        { 0u, KW_EINVAL }, { 0x8000u, KW_EINVAL }, { 0x300000u, KW_EINVAL }, { 0x400000u, KW_OK },
    };
    uint32_t i;

    for (i = 0; i < sizeof alone / sizeof alone[0]; i++) {      /* nobody but the node says anything */
        fitted(nor_chip_find("odd-mute"));
        nor_conf.size = alone[i].node;
        CHECK(nor_start_() == alone[i].r);
    }
    fitted(nor_chip_find("odd-sfdp"));
    table_says(0x017FFFFFu, 0x20);                  /* 3 MiB, and nobody to ask */
    CHECK(nor_start_() == KW_EINVAL);
    table_says(0x01FFFFFFu, 0xC7);                  /* "4 KiB are erased by the command for the whole chip" */
    CHECK(nor_start_() == KW_OK && kw_flash_erase(&nor, 0u, 4096u) == KW_ENOTSUP && nor_hw.count[0xC7] == 0u);
    table_says(0x01FFFFFFu, 0xD7);
    CHECK(nor_start_() == KW_OK && nor_priv.op_4k == 0xD7u);
    fitted(nor_chip_find("old-256K"));
    table_says(0x000FFFFFu, 0x20);
    CHECK(nor_start_() == KW_OK);
    read_only_at(0x20000u);
    CHECK(nor_hw.violations == 0u);
    kw_sim_violations = 0;
}
#endif

/* ---- the entry checks ------------------------------------------------------------------------------------ */
enum { READ, WRITE, ERASE };

static int refused_right(int r, int want, uint32_t a, uint32_t b, uint32_t c)
{
    int ok = kw_sweep_refused(&medium, "nor_guard", a, b, c, 0) && r == want;

    if (!WHOLE)
        forget();                                   /* or the first trip would hide all that follows */
    return ok;
}

static int request(int op, uint32_t off, uint32_t len)
{
    const uint32_t size = nor_hw.size, unit = nor_priv.erase_min;
    int inside = len != 0u && kw_sweep_in(off, len, size), r;
    int good = inside && (op != ERASE || (off % unit == 0u && len % unit == 0u));
    uint32_t i;

    if (len > (op == ERASE ? 0x20000u : MOST) && (good || !WHOLE))
        return 1;                                   /* the buffers of the test end here */
    if (KW_SWEEP_MUTANT == 2 && op == ERASE && (len == 0u || (off | len) % unit != 0u))
        return 1;                                   /* without any check it would never come to an end */
    r = op == READ ? kw_flash_read(&nor, off, back, len) :
        op == WRITE ? kw_flash_write(&nor, off, data, len) : kw_flash_erase(&nor, off, len);
    if (r != KW_OK)
        return refused_right(r, KW_EINVAL, (uint32_t)op, off, len) && !good;
    if (inside && op == READ && memcmp(back, should + off, len) != 0)
        kw_sweep_harm++;
    for (i = 0; inside && op != READ && i < len; i++)
        should[off + i] = op == WRITE ? (uint8_t)(should[off + i] & data[i]) : 0xFFu;
    return kw_sweep_accepted(&medium, "nor_guard", (uint32_t)op, off, len, op != READ) && good;
}

static void test_array(const char *part)
{
    static struct kw_sweep_set offs, lens;
    uint32_t i, j, bad = 0, size;
    int op;

    fresh(part);
    size = nor_hw.size;
    kw_sweep_edges(&offs, size, 4096);
    kw_sweep_add(&offs, 0x01000000u);
    kw_sweep_add(&offs, 0x01001000u);
    kw_sweep_add(&offs, 0xFFFFF000u);
    kw_sweep_edges(&lens, size, 4096);
    kw_sweep_add(&lens, 0xFFFFF000u);
    for (op = READ; op <= ERASE; op++)
        for (i = 0; i < offs.n; i++)
            for (j = 0; j < lens.n; j++)
                bad += !request(op, offs.v[i], lens.v[j]);
    bad += !kw_sweep_accepted(&medium, "nor_guard, at the end", size, 0, 0, 1);
    CHECK(bad == 0u && kw_guard_seen[KW_GUARD_NOR_L2] > 1000u && kw_guard_seen[KW_GUARD_NOR_L4] == 0u && trip().trips == 0u);
    CHECK(kw_flash_read(&nor, 0u, NULL, 4u) == KW_EINVAL && kw_flash_write(&nor, 0u, NULL, 4u) == KW_EINVAL);
}

/* A command of the user with an address, here a read and an erase. */
static void test_commands(const char *part)
{
    static struct kw_sweep_set addrs, lens;
    uint32_t i, j, bad = 0, size;

    fresh(part);
    size = nor_hw.size;
    nor_conf.user_ops = 0x2003u;
    kw_sweep_edges(&addrs, size, 4096);
    kw_sweep_add(&addrs, 0x01000000u);
    kw_sweep_add(&addrs, 0x01001000u);
    kw_sweep_edges(&lens, 512, 16);
    kw_sweep_add(&lens, size);
    for (i = 0; i < addrs.n; i++)
        for (j = 0; j <= lens.n; j++) {
            const uint32_t at = addrs.v[i], n = j < lens.n ? lens.v[j] : 0u;
            struct kw_flash_cmd c = { .opcode = 0x03, .addr_len = 3u, .addr = at, .data = back, .len = n };
            int good = at < size && kw_sweep_in(at, n, size), r;

            if (j == lens.n)
                c = (struct kw_flash_cmd){ .opcode = 0x20, .addr_len = 3u, .addr = at, .flags = KW_FLASH_CMD_WREN };
            if ((j < lens.n && n == 0u) || (n > MOST && (good || !WHOLE)) || (j == lens.n && good && at % 4096u != 0u))
                continue;                           /* what the chip makes of that is the business of the user */
            r = kw_flash_cmd(&nor, &c);
            if (r != KW_OK) {
                bad += !refused_right(r, KW_EINVAL, c.opcode, at, n) || good;
                continue;
            }
            if (good && j == lens.n)
                memset(should + at, 0xFF, 4096u);
            CHECK(kw_flash_read(&nor, 0u, back, 1u) == KW_OK);      /* it looks whether the chip is at work: the next one need not */
            bad += !kw_sweep_accepted(&medium, "nor_guard, a command", c.opcode, at, n, j == lens.n) || !good;
        }
    CHECK(bad == 0u && kw_guard_seen[KW_GUARD_NOR_L2] > 200u && kw_guard_seen[KW_GUARD_NOR_L4] == 0u && trip().trips == 0u);
    CHECK(kw_flash_cmd(&nor, &(struct kw_flash_cmd){ .opcode = 0x03, .addr_len = 11u, .data = back, .len = 4u }) == KW_EINVAL);
    CHECK(kw_flash_cmd(&nor, &(struct kw_flash_cmd){ .opcode = 0x03, .addr_len = 3u, .data = NULL, .len = 4u }) == KW_EINVAL);
}

/* Commands that change the array, as the chips take them: address bytes, and the lines of the address. */
static const struct { uint8_t op, bytes, lines; } forms[] = {
    { 0x02, 3, 0 }, { 0x20, 3, 0 }, { 0x32, 3, 0 }, { 0x52, 3, 0 }, { 0x81, 3, 0 }, { 0xA2, 3, 0 }, { 0xD7, 3, 0 }, { 0xD8, 3, 0 },
    { 0x12, 4, 0 }, { 0x21, 4, 0 }, { 0x34, 4, 0 }, { 0x3E, 4, KW_SPI_MEM_ADDR_4 }, { 0x5C, 4, 0 }, { 0xDC, 4, 0 },
};

/* One command that has to be refused by its form. */
static uint32_t bad_form(const struct kw_flash_cmd *c)
{
    int r;

    nor_conf.user_ops = c->opcode;
    r = kw_flash_cmd(&nor, c);
    if (r != KW_OK)
        return !refused_right(r, KW_EINVAL, c->opcode, c->addr_len, c->flags);
    (void)kw_flash_read(&nor, 0u, back, 1u);        /* it looks whether the chip is at work */
    kw_sim_time_advance(1000);
    (void)kw_sweep_accepted(&medium, "nor_guard, a form", c->opcode, c->addr_len, c->flags, 1);
    return 1u;
}

/* An address on more lines than the chip reads, or in other bytes: the chip takes a part of it and the rest from the data, and works
 * where nobody has looked. The first commands are made so that it finds a whole address, which nobody may write. */
static void test_forms(void)
{
    static const uint32_t targets[] = { 0x020000u, 0x000040u };
    static uint8_t made[9 + 16];
    struct kw_flash_cmd c;
    uint32_t i, k, n, lines, bad = 0, refused = 0;

    fresh("W25Q32JV");
    nor_chip_forbid(&nor_hw, 0u, 0x100000u);
    for (i = 0; i < 2u; i++) {
        memset(made, 0, sizeof made);
        for (k = 0; k < 9u; k++)                    /* 6 clocks have carried the address, 18 more are bits 17 to 0 on line 0 */
            made[k] = (uint8_t)(0xEEu | (targets[i] >> (17u - 2u * k) & 1u) << 4 | (targets[i] >> (16u - 2u * k) & 1u));
        c = (struct kw_flash_cmd){ .opcode = i == 0u ? 0x20 : 0x02, .addr_len = 3u, .addr = 0x2E0000u, .data = made, .len = i == 0u ? 9u : 25u,
                                   .flags = KW_FLASH_CMD_WREN | KW_SPI_MEM_OUT | KW_SPI_MEM_ADDR_4 | KW_SPI_MEM_DATA_4 };
        bad += bad_form(&c);
    }
    memset(made, 0, sizeof made);
    c = (struct kw_flash_cmd){ .opcode = 0x20, .addr_len = 3u, .addr = 0x2A0000u, .data = made, .len = 3u,
                               .flags = KW_FLASH_CMD_WREN | KW_SPI_MEM_OUT | KW_SPI_MEM_ADDR_2 | KW_SPI_MEM_DATA_2 };
    bad += bad_form(&c);
    for (i = 0; i <= sizeof forms / sizeof forms[0]; i++)
        for (n = 0; n <= 4u; n++)
            for (lines = 0; lines < 4u; lines++)
                for (k = 0; k < 6u; k++) {          /* without data, to the chip, from it; without and with the write enable */
                    const int known = i < sizeof forms / sizeof forms[0], out = k / 2u == 1u;

                    c = (struct kw_flash_cmd){ .opcode = known ? forms[i].op : 0xC5, .addr_len = (uint8_t)n, .addr = n != 0u ? 0x2A0000u : 0u,
                                               .data = out ? made : back, .len = k < 2u ? 0u : 4u,
                                               .flags = (uint8_t)(lines | (out ? KW_SPI_MEM_OUT : 0u) | (k & 1u ? KW_FLASH_CMD_WREN : 0u)) };
                    if (known ? n == forms[i].bytes && lines == forms[i].lines : lines == 0u || k == 4u)
                        continue;
                    refused++;
                    bad += bad_form(&c);
                }
    CHECK(bad == 0u && refused > 1000u && trip().trips == 0u);
    /* The last check alone. */
    bad = 0;
    for (i = 0; i <= sizeof forms / sizeof forms[0]; i++)
        for (n = 0; n <= 4u; n++)
            for (lines = 0; lines < 4u; lines++) {
                const int known = i < sizeof forms / sizeof forms[0], good = known ? n == forms[i].bytes && lines == forms[i].lines : lines == 0u;

                bad += nor_issue(&nor, NOR_CMD(known ? forms[i].op : 0xC5, n, 0, lines) | NOR_UNIT(NOR_USER), 0x2A0000u, 0u) !=
                       (good ? KW_OK : KW_EGUARD);
            }
    CHECK(bad == 0u);
    forget();
    CHECK(kw_sweep_refused(&medium, "nor_guard, all forms", 0, 0, 0, 1) || !WHOLE);
}

/* ---- the security registers -------------------------------------------------------------------------------- */
static uint8_t *cells(uint32_t off, uint32_t size) { return sec_should + off / size * sizeof nor_hw.sec[0] + off % size; }

static void test_security(const char *part)
{
    static struct kw_sweep_set offs, lens;
    uint32_t i, j, k, all, size, count, bad = 0, otp, reg;
    int op;

    fresh(part);
    medium.bytes = 4096u;                           /* the array is not what this is about */
    otp = (nor_priv.fam->sec & NOR_SEC_OTP) != 0u;
    count = (nor_priv.fam->sec >> 2) & 3u;
    size = 1u << (nor_priv.fam->sec >> 4);
    all = count * size;
    CHECK(count != 0u && (otp ? count == nor_hw.p->otp && size == 512u : count == nor_hw.p->nsec && size == nor_hw.p->secsz));
    kw_sweep_edges(&offs, all, size);
    kw_sweep_wraps(&offs, 4096);
    kw_sweep_add(&offs, (1u << 20) * (uint64_t)size);       /* the number of the register wraps in 32 bits: register 0 */
    kw_sweep_add(&offs, 0xFFFFFFFFu - size + 1u);
    kw_sweep_edges(&lens, all, size);
    kw_sweep_add(&lens, 0xFFFFFFFFu - size + 1u);
    for (op = READ; op <= ERASE; op++)
        for (i = 0; i < offs.n; i++)
            for (j = 0; j < lens.n; j++) {
                const uint32_t off = offs.v[i], len = lens.v[j];
                int inside = len != 0u && kw_sweep_in(off, len, all), want = inside ? KW_OK : KW_EINVAL, r;

                reg = off / size < count ? off / size : 0u;
                if (op == ERASE && inside && (off % size != 0u || len % size != 0u))
                    want = KW_EINVAL;
                if (op == ERASE && otp != 0u)
                    want = KW_ENOTSUP;
                if (op != READ && want == KW_OK && off % size + (uint64_t)len > size)
                    want = KW_EPERM;                        /* more than the register that is open */
                if (len > MOST && !WHOLE)
                    continue;
                nor_chip_allow_sec(&nor_hw, op == READ ? 15u : 1u << reg);
                CHECK(op == READ || open_sec(reg) == KW_OK);
                r = op == READ ? kw_flash_sec_read(&nor, off, back, len) :
                    op == WRITE ? kw_flash_sec_write(&nor, off, data, len) : kw_flash_sec_erase(&nor, off, len);
                if (r != KW_OK) {
                    bad += !refused_right(r, want, (uint32_t)op, off, len);
                } else {
                    for (k = 0; inside && k < len; k++)
                        if (op == READ ? back[k] != *cells(off + k, size) : op == ERASE)
                            op == READ ? (void)kw_sweep_harm++ : (void)(*cells(off + k, size) = 0xFF);
                        else if (op == WRITE)
                            *cells(off + k, size) &= data[k];
                    bad += !kw_sweep_accepted(&medium, "nor_guard, a register", (uint32_t)op, off, len, 0) || want != KW_OK;
                }
                if (memcmp(nor_hw.sec, sec_should, sizeof sec_should) != 0 || nor_hw.otp_mode != 0u) {
                    kw_sweep_harm++;
                    bad++;
                    memcpy(sec_should, nor_hw.sec, sizeof sec_should);
                }
                if (op == READ)
                    continue;
                r = kw_flash_sec_write(&nor, reg * size, data, 1u);         /* used up, whatever came of it */
                bad += r != KW_EPERM && (KW_GUARD_MUT) != KW_GUARD_BIT(NOR_SEC);
                nor_hw.sec[reg][0] = sec_should[reg * sizeof nor_hw.sec[0]];
            }
    CHECK(bad == 0u && kw_guard_seen[KW_GUARD_NOR_L4] == 0u && trip().trips == 0u && nor_hw.one_time_sets == 0u);
}

/* The first check of nor_sec(), behind an entry that does not hold: the number of the register would go round in the shift, and an
 * erase of a part would clear all of the register. The check of each command sees nothing wrong with either. */
static void test_sec_judge(const char *part)
{
    uint32_t i, cycles, held = 1u, size, all, otp;

    fresh(part);
    otp = (nor_priv.fam->sec & NOR_SEC_OTP) != 0u;
    size = 1u << (nor_priv.fam->sec >> 4);
    all = ((nor_priv.fam->sec >> 2) & 3u) * size;
    CHECK(kw_spi_lock(&kw_dev_spi0) == KW_OK);
    for (i = 0; i < 9u; i++) {
        const struct { uint32_t what, off, len; } t[9] = {
            { SEC_READ, size << 20, 4u }, { SEC_WRITE, size << 20, 4u }, { SEC_ERASE, size << 20, size }, { SEC_ERASE, 0u, 1u },
            { SEC_ERASE, 0u, size - 1u }, { SEC_READ, all, 1u }, { SEC_WRITE, all - 1u, 2u }, { SEC_ERASE, all, size },
            { SEC_READ, all - 4u, 0xFFFFFFFFu },
        };

        if (t[i].what == SEC_ERASE && otp != 0u)
            continue;                               /* it has none */
        nor_priv.sec_now = (uint8_t)(t[i].off / size + 1u);
        if (t[i].off == size << 20)
            nor_priv.sec_now = 1u;
        cycles = nor_hw.cycles;
        CHECK(nor_sec(&nor, t[i].what, t[i].off, back, t[i].len, &held) == KW_EGUARD && nor_hw.cycles == cycles);
        CHECK(memcmp(nor_hw.sec, sec_should, sizeof sec_should) == 0 && nor_hw.otp_mode == 0u);
        forget();
    }
    nor_priv.sec_now = 0u;
    kw_spi_unlock(&kw_dev_spi0);
}

/* One permission, for one call, for one register. */
static void test_unlock(const char *part)
{
    struct kw_flash_info fi;
    struct kw_flash_prot q = { { 0u, 0u }, { 0u, 0u }, 0, 0, 0, 0 };
    uint32_t n, writes, i;

    fresh(part);
    CHECK(kw_flash_info(&nor, &fi) == KW_OK && fi.sec_count >= 2u);
    n = fi.sec_size;
    writes = nor_hw.writes;
    CHECK(kw_flash_sec_write(&nor, 0u, data, 4u) == KW_EPERM);
    CHECK(kw_flash_sec_erase(&nor, 0u, n) == ((nor_priv.fam->sec & NOR_SEC_OTP) != 0u ? KW_ENOTSUP : KW_EPERM));
    CHECK(kw_flash_sec_unlock(&nor, 0u, KW_FLASH_SEC_KEY(1u)) == KW_EINVAL && kw_flash_sec_unlock(&nor, 0u, 0u) == KW_EINVAL);
    CHECK(kw_flash_sec_unlock(&nor, 0u, KW_FLASH_SEAL_KEY(KW_FLASH_SEAL_SEC(0))) == KW_EINVAL);
    CHECK(open_sec(fi.sec_count) == KW_ENOTSUP && open_sec(0xFFFFFFFFu) == KW_ENOTSUP && open_sec(256u) == KW_ENOTSUP);
    CHECK(kw_flash_sec_write(&nor, 0u, data, 4u) == KW_EPERM);              /* nothing of that has opened it */
    CHECK(open_sec(1u) == KW_OK && kw_flash_sec_write(&nor, 0u, data, 4u) == KW_EPERM);
    CHECK(kw_flash_sec_write(&nor, n, data, 4u) == KW_EPERM);               /* the attempt has used it up */
    CHECK(open_sec(0u) == KW_OK && kw_flash_sec_write(&nor, n - 1u, data, 2u) == KW_EPERM);
    CHECK(open_sec(0u) == KW_OK && kw_flash_sec_unlock(&nor, 0u, 1u) == KW_EINVAL && kw_flash_sec_write(&nor, 0u, data, 4u) == KW_EPERM);
    for (i = 0; i < 6u; i++) {                      /* any call of somebody else */
        CHECK(open_sec(0u) == KW_OK);
        switch (i) {
        case 0: CHECK(kw_flash_read(&nor, 0u, back, 1u) == KW_OK); break;
        case 1: CHECK(kw_flash_read(&nor, 0u, NULL, 1u) == KW_EINVAL); break;
        case 2: CHECK(kw_flash_sec_read(&nor, 0u, back, 1u) == KW_OK); break;
        case 3: CHECK(kw_flash_protection(&nor, &q) == KW_OK); break;
        case 4: CHECK(kw_flash_sec_write(&nor, 0u, NULL, 1u) == KW_EINVAL); break;
        default: CHECK(nor_start_() == KW_OK); break;                       /* a resume */
        }
        CHECK(kw_flash_sec_write(&nor, 0u, data, 4u) == KW_EPERM);
    }
    CHECK(nor_hw.writes == writes && memcmp(nor_hw.sec, sec_should, sizeof sec_should) == 0);
    CHECK(open_sec(1u) == KW_OK && kw_flash_info(&nor, &fi) == KW_OK && kw_flash_sec_write(&nor, n + 8u, data, 4u) == KW_OK);
    CHECK(memcmp(nor_hw.sec[1] + 8, data, 4) == 0 && nor_hw.sec[0][8] == 0xFFu && kw_flash_sec_write(&nor, n, data, 1u) == KW_EPERM);
    nor_conf.flags = SPI_NOR_F_RO;
    CHECK(open_sec(0u) == KW_EPERM);
    nor_conf.flags = 0u;
    if (kw_sim_violations != 0u)
        CHECK(!"a violation");
}

/* ---- the last check ------------------------------------------------------------------------------------------ */
struct issue {
    uint32_t cmd, touched, page;                    /* touched: what an erase changes, 0: its data; page: a program stays in it */
};

static void issue_all(const struct issue *t, uint32_t n, uint32_t size, uint32_t *refused, uint32_t *bad)
{
    static struct kw_sweep_set addrs, lens;
    uint32_t i, j, k, before, tapped;

    kw_sweep_edges(&addrs, size, 4096);
    kw_sweep_add(&addrs, 0x01000000u);              /* the start of the chip, for one that looks at 24 bits */
    kw_sweep_add(&addrs, 0x01001000u);
    kw_sweep_add(&addrs, 0x01010000u);
    kw_sweep_add(&addrs, size - 0x8000u);
    kw_sweep_add(&addrs, size - 0x10000u);
    kw_sweep_add(&addrs, size - 256u);
    kw_sweep_edges(&lens, 256, 16);
    for (i = 0; i < n; i++)
        for (j = 0; j < addrs.n; j++)
            for (k = 0; k < (t[i].touched != 0u ? 1u : lens.n); k++) {
                const uint32_t a = addrs.v[j], len = t[i].touched != 0u ? 0u : lens.v[k];
                int good = t[i].touched != 0u ? kw_sweep_in(a, t[i].touched, size) && a % t[i].touched == 0u :
                                                kw_sweep_in(a, len, size) && (t[i].page == 0u || a % 256u + (uint64_t)len <= 256u), r;

                if (len == 0u && t[i].touched == 0u)
                    continue;                       /* a command of the user: test_commands() */
                before = nor_hw.cycles;
                tapped = spi_mem_tap_commands;
                /* Through the senders, too, when it has to be refused; not in a build that would send it. */
                r = good || !WHOLE ? nor_issue(&nor, t[i].cmd, a, len) :
                    t[i].page != 0u || t[i].touched != 0u ? nor_begin(&nor, t[i].cmd, a, data, len) : nor_addr_io(&nor, t[i].cmd, a, back, len);
                *refused += !good;
                *bad += r != (good ? KW_OK : KW_EGUARD) || nor_hw.cycles != before || tapped != spi_mem_tap_commands || nor_hw.wel != 0u;
            }
}

static void test_issue(void)
{
    static const struct issue array[] = {
        { NOR_CMD(0x03, 3, 0, 0), 0, 0 }, { NOR_CMD(0x0B, 3, 8, 0), 0, 0 }, { NOR_CMD(0xEB, 3, 6, QUAD_1144), 0, 0 },
        { NOR_CMD(0x3D, 3, 0, 0), 0, 0 }, { NOR_CMD(0x02, 3, 0, 0) | NOR_UNIT(8), 0, 1 },
        { NOR_CMD(0x32, 3, 0, KW_SPI_MEM_DATA_4) | NOR_UNIT(8), 0, 1 },
        { NOR_CMD(0x81, 3, 0, 0) | NOR_UNIT(8), 256, 0 }, { NOR_CMD(0x20, 3, 0, 0) | NOR_UNIT(12), 4096, 0 },
        { NOR_CMD(0x52, 3, 0, 0) | NOR_UNIT(15), 0x8000, 0 }, { NOR_CMD(0xD8, 3, 0, 0) | NOR_UNIT(16), 0x10000, 0 },
        { NOR_CMD(0x36, 3, 0, 0) | NOR_UNIT(NOR_LOCK), 2048, 0 }, { NOR_CMD(0xE0, 4, 0, 0), 0, 0 }, { NOR_CMD(0xE1, 4, 0, 0), 0, 0 },
    };
    static const char *const regs[] = { "W25Q32JV", "GD25Q16E", "P25Q16H", "GD25Q32E" };
    const uint32_t sec_read = NOR_CMD(0x48, 3, 8, 0) | NOR_IN_SEC, sec_prog = NOR_CMD(0x42, 3, 0, 0) | NOR_UNIT(8) | NOR_IN_SEC;
    const uint32_t otp_read = NOR_CMD(0x0B, 3, 8, 0) | NOR_IN_SEC, otp_prog = NOR_CMD(0x02, 3, 0, 0) | NOR_UNIT(8) | NOR_IN_SEC;
    uint32_t i, a, n, bad = 0, refused = 0;

    for (i = 0; i < 2u; i++) {
        fresh(i == 0u ? "P25Q16H" : "W25Q128JV");
        issue_all(array, sizeof array / sizeof array[0], nor_hw.size, &refused, &bad);
        CHECK(bad == 0u && refused > 1000u && kw_guard_seen[KW_GUARD_NOR_L4] == refused);
        refused = 0;
        if (KW_CFG_STORAGE_GUARD > 1)
            CHECK(trip().site == KW_GUARD_SITE_NOR && trip().trips != 0u);
    }
    /* A limit that is wrong and well sealed: three address bytes are three. */
    kw_seal_set(&nor_priv.top, 0x7FFFFFFFu);
    CHECK(nor_issue(&nor, NOR_CMD(0x20, 3, 0, 0) | NOR_UNIT(12), 0x01000000u, 0u) == KW_EGUARD);
    CHECK(nor_issue(&nor, NOR_CMD(0x03, 3, 0, 0), 0x00FFFFFFu, 2u) == KW_EGUARD);

    for (i = 0; i < sizeof regs / sizeof regs[0]; i++) {        /* registers at 0, 1000h, 2000h, 3000h */
        fresh(regs[i]);
        for (a = 0; a < 0x5000u; a += 0x80u)
            for (n = 0x40u; n <= 0x800u; n *= 2u) {
                const uint32_t k = (a >> 12) - nor_hw.p->sec0;
                int in = k < nor_hw.p->nsec && (a & 0xFFFu) + n <= nor_hw.p->secsz;

                nor_priv.sec_now = (uint8_t)(k + 1u);
                bad += nor_issue(&nor, sec_read, a, n) != (in ? KW_OK : KW_EGUARD);
                bad += nor_issue(&nor, sec_prog, a, n) != (in && (a & 255u) + n <= 256u ? KW_OK : KW_EGUARD);
                nor_priv.sec_now = (uint8_t)(k + 2u);       /* another one is open, or none */
                bad += nor_issue(&nor, sec_prog, a, n) != KW_EGUARD || nor_issue(&nor, sec_read, a, n) != (in ? KW_OK : KW_EGUARD);
                nor_priv.sec_now = 0u;
                bad += nor_issue(&nor, sec_prog, a, n) != KW_EGUARD;
            }
        for (a = 0; a < 0x5000u; a += 0x100u) {
            nor_priv.sec_now = (uint8_t)((a >> 12) - nor_hw.p->sec0 + 1u);
            bad += nor_issue(&nor, NOR_CMD(0x44, 3, 0, 0) | NOR_UNIT(nor_priv.fam->sec >> 4) | NOR_IN_SEC, a, 0u) !=
                   ((a & 0xFFFu) == 0u && (a >> 12) - nor_hw.p->sec0 < nor_hw.p->nsec ? KW_OK : KW_EGUARD);
        }
        bad += nor_issue(&nor, sec_read, 0x01001000u, 4u) != KW_EGUARD;
    }
    CHECK(bad == 0u);
    /* The OTP area of Macronix has the commands of the array: the mode of the chip decides what they mean. */
    fresh("MX25L6433F");
    CHECK(nor_issue(&nor, otp_prog, 0u, 4u) == KW_EGUARD && nor_issue(&nor, nor_writes[0], 0u, 4u) == KW_OK);
    nor_priv.state |= NOR_ST_OTP;
    CHECK(nor_issue(&nor, otp_prog, 0u, 4u) == KW_EGUARD);      /* nobody has opened it */
    nor_priv.sec_now = 1u;
    CHECK(nor_issue(&nor, otp_prog, 0u, 4u) == KW_OK && nor_issue(&nor, nor_writes[0], 0u, 4u) == KW_EGUARD);
    CHECK(nor_issue(&nor, nor_reads[0], 0u, 4u) == KW_EGUARD && nor_issue(&nor, otp_read, 0x3FCu, 4u) == KW_OK);
    CHECK(nor_issue(&nor, otp_read, 0x3FDu, 4u) == KW_EGUARD && nor_issue(&nor, otp_read, 0x1FFu, 2u) == KW_EGUARD);
    CHECK(nor_issue(&nor, otp_read, 0x400u, 1u) == KW_EGUARD);
    nor_priv.state &= (uint8_t)~NOR_ST_OTP;
    nor_priv.sec_now = 0u;
    CHECK(kw_sim_violations == 0u);
}

/* ---- memory is corrupt ----------------------------------------------------------------------------------------- */
/* A request behind the end of the chip, with a plain limit that something has overwritten. */
static void stopped(int r, uint32_t writes, uint32_t site)
{
    CHECK(r == KW_EGUARD && nor_hw.writes == writes && nor_hw.wel == 0u && memcmp(nor_array, should, nor_hw.size) == 0);
#if KW_CFG_STORAGE_GUARD > 1
    CHECK(trip().trips == 1u && trip().site == site);
#else
    (void)site;
#endif
    forget();
}

static void test_wild_write(void)
{
    static const uint32_t limits[] = { 0xFFFFFFFFu, 0x01000000u };
    uint32_t i, size, writes;

    for (i = 0; i < 2u; i++) {
        fresh("P25Q32SH");
        size = nor_hw.size;
        nor_priv.size = limits[i];
        writes = nor_hw.writes;
        stopped(kw_flash_read(&nor, size, back, 4u), writes, KW_GUARD_SITE_NOR);
        stopped(kw_flash_read(&nor, size - 2u, back, 4u), writes, KW_GUARD_SITE_NOR);
        stopped(kw_flash_write(&nor, size, data, 4u), writes, KW_GUARD_SITE_NOR);
        stopped(kw_flash_write(&nor, size - 1024u, data, 2048u), writes, KW_GUARD_SITE_NOR);    /* nor its first half */
        stopped(kw_flash_erase(&nor, size, 4096u), writes, KW_GUARD_SITE_NOR);
        stopped(kw_flash_erase(&nor, size - 0x20000u, 0x40000u), writes, KW_GUARD_SITE_NOR);
        nor_conf.user_ops = 0x20u;
        stopped(kw_flash_cmd(&nor, &(struct kw_flash_cmd){ .opcode = 0x20, .addr_len = 3u, .addr = size, .flags = KW_FLASH_CMD_WREN }),
                writes, KW_GUARD_SITE_NOR);
        CHECK(kw_flash_read(&nor, 0u, back, 4u) == KW_OK && kw_sim_violations == 0u);
    }
    fresh("P25Q32SH");                              /* smaller: "erase all of it" would be the command for the whole chip */
    nor_priv.size = 0x10000u;
    stopped(kw_flash_erase(&nor, 0u, 0x10000u), nor_hw.writes, KW_GUARD_SITE_NOR);
    CHECK(nor_hw.count[0xC7] == 0u);
    fresh("W25Q32JV");
    nor_priv.erase_min = 1u;
    stopped(kw_flash_erase(&nor, 0u, 100u), nor_hw.writes, KW_GUARD_SITE_NOR);
    fresh("W25Q32JV");                              /* the opcode of the 4 KiB erase: another one erases more, or something else */
    for (i = 1u; i < 256u; i++) {
        if (i == 0x20u || i == 0xD7u || (((KW_GUARD_MUT) & KW_GUARD_BIT(NOR_L4)) != 0u && i != 0xD8u))
            continue;
        nor_priv.op_4k = (uint8_t)i;
        stopped(kw_flash_erase(&nor, 0x200000u, 4096u), nor_hw.writes, KW_GUARD_SITE_NOR);
    }
    if (((KW_GUARD_MUT) & KW_GUARD_BIT(NOR_L4)) == 0u) {    /* the row of the program command: there are three */
        nor_priv.wr = 3u;
        stopped(kw_flash_write(&nor, 0u, data, 4u), nor_hw.writes, KW_GUARD_SITE_NOR);
    }
    CHECK(kw_sim_violations == 0u);
}

#if KW_CFG_STORAGE_GUARD > 1
static void test_broken_seal(void)
{
    static const uint32_t v[] = { 0x7FFFFFFFu, 0u };
    uint32_t i, writes, cycles;

    for (i = 0; i < 2u; i++) {
        fresh("W25Q32JV");
        nor_priv.top.v = v[i];
        writes = nor_hw.writes;
        cycles = nor_hw.cycles;
        stopped(kw_flash_read(&nor, 0u, back, 4u), writes, KW_GUARD_SITE_SEAL);
        CHECK(nor_hw.cycles == cycles);
        stopped(kw_flash_write(&nor, 0u, data, 4u), writes, KW_GUARD_SITE_SEAL);
        stopped(kw_flash_erase(&nor, 0u, 4096u), writes, KW_GUARD_SITE_SEAL);
        stopped(kw_flash_sec_read(&nor, 0u, back, 4u), writes, KW_GUARD_SITE_SEAL);
        CHECK(open_sec(0u) == KW_OK);
        stopped(kw_flash_sec_write(&nor, 0u, data, 4u), writes, KW_GUARD_SITE_SEAL);
        CHECK(nor_start_() == KW_OK && kw_flash_write(&nor, 0u, data, 4u) == KW_OK);        /* a new start knows the size again */
        should[0] &= data[0]; should[1] &= data[1]; should[2] &= data[2]; should[3] &= data[3];
        CHECK(memcmp(nor_array, should, nor_hw.size) == 0);
    }
}

/* Behind a trip, anywhere in the system, nothing is written; reads go on. */
static void test_latch(void)
{
    struct kw_flash_range r = { 0x200000u, 0x200000u };
    uint32_t cycles, i;
    uint8_t v;

    fresh("W25Q32JV");
    nor_conf.user_ops = 0x0402209Fu;
    /* A harmless command leaves the write enable in the chip: from here on an erase needs no flag. */
    CHECK(kw_flash_cmd(&nor, &(struct kw_flash_cmd){ .opcode = 0x9F, .data = back, .len = 3u, .flags = KW_FLASH_CMD_WREN }) == KW_OK);
    CHECK(nor_hw.wel != 0u);
    CHECK(open_sec(0u) == KW_OK && kw_guard_trip(KW_GUARD_SITE_RAMDEV, 1u, 2u) == KW_EGUARD);
    cycles = nor_hw.cycles;
    CHECK(kw_flash_sec_write(&nor, 0u, data, 4u) == KW_EGUARD && kw_flash_write(&nor, 0u, data, 4u) == KW_EGUARD);
    CHECK(kw_flash_erase(&nor, 0u, 4096u) == KW_EGUARD && kw_flash_sec_erase(&nor, 0u, 256u) == KW_EGUARD && open_sec(0u) == KW_EGUARD);
    CHECK(kw_flash_seal(&nor, KW_FLASH_SEAL_SEC(0), KW_FLASH_SEAL_KEY(KW_FLASH_SEAL_SEC(0))) == KW_EGUARD);
    CHECK(kw_flash_cmd(&nor, &(struct kw_flash_cmd){ .opcode = 0x20, .addr_len = 3u, .flags = KW_FLASH_CMD_WREN }) == KW_EGUARD);
    for (i = 0; i < 4u; i++) {                      /* 20h; 02h with data to the chip, and with nobody who drives the line; any without data */
        const struct kw_flash_cmd c = { .opcode = i == 0u ? 0x20 : i == 3u ? 0x04 : 0x02, .addr_len = i == 3u ? 0u : 3u, .data = back,
                                        .len = i == 1u || i == 2u ? 4u : 0u, .flags = i == 1u ? KW_SPI_MEM_OUT : 0u };
        CHECK(kw_flash_cmd(&nor, &c) == KW_EGUARD);
    }
    CHECK(kw_flash_sreg(&nor, 3u, 0x6020u, &v) == KW_EGUARD && kw_flash_protect(&nor, &r, KW_FLASH_PROT_STORED) == KW_EGUARD);
    CHECK(nor_hw.cycles == cycles && kw_guard_seen[KW_GUARD_LATCH] == 13u && nor_hw.one_time_sets == 0u);
    CHECK(kw_flash_sreg(&nor, 3u, 0u, &v) == KW_OK && kw_flash_sreg(&nor, 3u | KW_FLASH_SREG_VOLATILE, 0x6020u, &v) == KW_OK);
    CHECK(kw_flash_read(&nor, 5u, back, 700u) == KW_OK && memcmp(back, should + 5, 700) == 0 && kw_flash_sec_read(&nor, 0u, back, 4u) == KW_OK);
    CHECK(kw_flash_cmd(&nor, &(struct kw_flash_cmd){ .opcode = 0x9F, .data = back, .len = 3u }) == KW_OK && back[0] == 0xEFu);
    CHECK(kw_flash_protect(&nor, &r, KW_FLASH_PROT_VOLATILE) == KW_OK);
    CHECK(trip().trips == 1u && trip().site == KW_GUARD_SITE_RAMDEV);
    forget();
}
#endif

int main(void)
{
    static const char *const sec[] = { "W25Q32JV", "GD25Q32E", "GD25Q16E", "P25Q16H", "PY25Q64HA", "MX25L3233F", "MX25L6433F" };
    uint32_t i;

#if KW_CFG_SPI_NOR_SFDP
    for (i = 0; i < nor_chip_nparts && nor_chip_parts[i].maker != 0; i++)
        test_capacity(i);
    test_capacity_unknown();
#endif
    test_array("P25Q16H");
    test_array("W25Q32JV");
    if (KW_SWEEP_MUTANT != 2)                       /* there each forbidden access compares and copies all of the chip */
        test_array("W25Q128JV");
    test_commands("W25Q32JV");
    test_commands("W25Q128JV");
    for (i = 0; i < sizeof sec / sizeof sec[0]; i++)
        test_security(sec[i]);
    if (WHOLE) {                                    /* the functions behind the entry, called alone */
        test_sec_judge("W25Q32JV");
        test_sec_judge("GD25Q16E");
        test_sec_judge("MX25L6433F");
    }
    test_forms();
    test_unlock("W25Q32JV");
    test_unlock("MX25L6433F");
    test_issue();
    test_wild_write();
#if KW_CFG_STORAGE_GUARD > 1
    test_broken_seal();
    test_latch();
#endif
    kw_sweep_verdict();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

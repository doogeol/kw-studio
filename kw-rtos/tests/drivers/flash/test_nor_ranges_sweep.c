/* Requests of every size at every place that breaks a check, by physical address, for chips of several sizes: kw_flash_read(),
 * _write() and _erase() either say KW_EINVAL and the chip has seen nothing, or they touch exactly the bytes that they name. The
 * address is judged twice: with all its 32 bits between the driver and the controller (spi_mem_tap.h), and in the chip.
 *
 * There are no partitions here: a physical address reaches all of the chip, its first and its last unit. No request may get as
 * far as the last check of the driver (kw/guard.h): test_flash_guard.c looks at that one, and at every layer alone. */
#include "kw_stub_kernel.h"
#include "kw_sweep.h"
#include "nor_world.h"
#include "spi_mem_tap.h"
#define kw_spi_mem_owner spi_mem_tap_owner
#include "../../../drivers/flash/spi_nor.c"
#undef kw_spi_mem_owner

KW_SWEEP_MAIN

const struct spi_nor_part kw_board_nor_parts[] = { { { 0x1F, 0x86, 0x01 }, 0xC0, NOR_FAMILY_BOARD | 0, 0 } };
const uint32_t kw_board_nor_nparts = 1;
const struct spi_nor_family kw_board_nor_families[] = { { .t_w = 15, .t_pp = 3, .t_4k = 40, .mhz = 50 } };

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 30) printf("FAIL %s:%d %s   [%s]\n", __FILE__, __LINE__, #c, \
        kw_sim_last_violation()); } } while (0)

#define LONGEST 700u                        /* a longer read or write that is allowed would only take time */
#define ERASE_MOST 0x20000u
static uint8_t should[NOR_ARRAY], data[LONGEST], back[LONGEST];
static struct kw_sweep_medium medium = { nor_array, should, 0, &nor_hw.cycles, 0, 0 };

static void fresh(const char *part)
{
    uint32_t i;

    nor_world_keep(&kw_dev_spi0, nor_chip_find(part));
    nor_hw.t_pp = nor_hw.t_4k = nor_hw.t_64k = 50;
    for (i = 0; i < nor_hw.size; i++)
        nor_array[i] = (uint8_t)(i * 7u + (i >> 8) + (i >> 16));
    for (i = 0; i < LONGEST; i++)
        data[i] = (uint8_t)(i * 31u + 5u);
    CHECK(nor_start_() == KW_OK && nor_priv.size == nor_hw.size);
    spi_mem_tap_size = nor_hw.size;
    medium.bytes = nor_hw.size;
    kw_sweep_begin(&medium);
}

enum { READ, WRITE, ERASE };

static int request(int op, uint32_t off, uint32_t len)
{
    const uint32_t size = nor_hw.size, unit = nor_priv.erase_min;
    int inside = len != 0u && kw_sweep_in(off, len, size), r;
    int good = inside && (op != ERASE || (off % unit == 0u && len % unit == 0u));
    uint32_t i;

    if (good && len > (op == ERASE ? ERASE_MOST : LONGEST))
        return 1;
    if (KW_SWEEP_MUTANT != 0 && len > (op == ERASE ? ERASE_MOST : LONGEST))
        return 1;                           /* the buffers of the test end here */
    if (KW_SWEEP_MUTANT == 2 && op == ERASE && (len == 0u || (off | len) % unit != 0u))
        return 1;                           /* without any check it would never come to an end */
    r = op == READ ? kw_flash_read(&nor, off, back, len) :
        op == WRITE ? kw_flash_write(&nor, off, data, len) : kw_flash_erase(&nor, off, len);
    if (r != KW_OK)
        return kw_sweep_refused(&medium, "spi_nor", (uint32_t)op, off, len, 0) && !good && r == KW_EINVAL;
    if (inside && op == READ && memcmp(back, should + off, len) != 0)
        kw_sweep_harm++;
    for (i = 0; inside && op != READ && i < len; i++)
        should[off + i] = op == WRITE ? (uint8_t)(should[off + i] & data[i]) : 0xFFu;
    return kw_sweep_accepted(&medium, "spi_nor", (uint32_t)op, off, len, op != READ) && good;
}

static void test_sweep(const char *part)
{
    static struct kw_sweep_set offs, lens;
    uint32_t i, j, bad = 0, seed = 3, size;
    int op;

    fresh(part);
    size = nor_hw.size;
    kw_sweep_edges(&offs, size, 4096);
    kw_sweep_add(&offs, 0x01000000u);
    kw_sweep_add(&offs, 0x01001000u);
    kw_sweep_add(&offs, 0xFFFFF000u);
    kw_sweep_add(&offs, size - 256u);
    kw_sweep_edges(&lens, size, 4096);
    kw_sweep_add(&lens, 0x01000000u);
    kw_sweep_add(&lens, 0xFFFFF000u);
    for (op = READ; op <= ERASE; op++)
        for (i = 0; i < offs.n; i++)
            for (j = 0; j < lens.n; j++)
                bad += !request(op, offs.v[i], lens.v[j]);
    for (i = 0; i < 100000u; i++) {
        uint32_t off = kw_sweep_rnd(&seed), len = kw_sweep_rnd(&seed);

        if (i % 100u == 0u) {
            off %= 2u * size;
            len %= LONGEST;
        }
        bad += !request((int)(i % 3u), off, len);
    }
    bad += !kw_sweep_accepted(&medium, "spi_nor, at the end", size, 0, 0, 1);
    CHECK(bad == 0u && spi_mem_tap_addressed != 0u);
    CHECK(kw_guard_seen[KW_GUARD_NOR_L2] > 1000u && kw_guard_seen[KW_GUARD_NOR_L4] == 0u && kw_guard_record.trips == 0u);
    /* The first and the last unit of the chip. */
    CHECK(kw_flash_erase(&nor, 0, 4096) == KW_OK && kw_flash_erase(&nor, size - 4096u, 4096) == KW_OK);
    CHECK(kw_flash_write(&nor, 0, data, 16) == KW_OK && kw_flash_write(&nor, size - 16u, data, 16) == KW_OK);
    CHECK(memcmp(nor_array, data, 16) == 0 && memcmp(nor_array + size - 16u, data, 16) == 0 && kw_sim_violations == 0u);
}

/* The judges themselves: what a driver without a check would send. */
static void test_judges(void)
{
    uint32_t v;

    fresh("W25Q32JV");
    CHECK(kw_spi_lock(&kw_dev_spi0) == KW_OK && nor_wren(&nor) == KW_OK);
    /* The chip would see sector 1. The tap stands in front of the controller, which refuses the address as well. */
    CHECK(nor_raw(&nor, NOR_CMD(0x20, 3, 0, 0), 0x01001000u, NULL, 0) == KW_EINVAL && nor_array[0x1000] == should[0x1000]);
    CHECK(kw_sim_violations == 1u && strstr(kw_sim_last_violation(), "spi_mem_tap") != NULL);
    CHECK(nor_wait(&nor, 100) == KW_OK && nor_wren(&nor) == KW_OK);
    kw_sim_violations = 0;
    CHECK(nor_raw(&nor, NOR_CMD(0x20, 3, 0, 0), 0x00400000u, NULL, 0) == KW_OK && kw_sim_violations == 2u);  /* both */
    CHECK(nor_wait(&nor, 100) == KW_OK && nor_wren(&nor) == KW_OK);
    kw_sim_violations = 0;
    nor_chip_forbid(&nor_hw, 0x2000u, 0x3000u);
    CHECK(nor_raw(&nor, NOR_CMD(0x20, 3, 0, 0), 0x2000u, NULL, 0) == KW_OK && kw_sim_violations == 1u);
    CHECK(nor_wait(&nor, 100) == KW_OK);
    nor_chip_allow_sec(&nor_hw, 1u << 1);
    kw_sim_violations = 0;
    CHECK(nor_raw(&nor, NOR_CMD(0x48, 3, 8, 0), 0x2000u, &v, 4) == KW_OK && kw_sim_violations == 0u);        /* register 1 */
    CHECK(nor_raw(&nor, NOR_CMD(0x48, 3, 8, 0), 0x3000u, &v, 4) == KW_OK && kw_sim_violations == 1u);
    kw_sim_violations = 0;
    CHECK(nor_raw(&nor, NOR_CMD(0x03, 3, 0, 0), 0x003FFFFEu, &v, 4) == KW_OK && kw_sim_violations == 2u);
    kw_sim_violations = 0;
    kw_spi_unlock(&kw_dev_spi0);
}

int main(void)
{
    test_sweep("old-256K");
    test_sweep("P25Q16H");                  /* erases pages, too */
    test_sweep("W25Q32JV");
    test_sweep("PY25Q64HA");
    test_sweep("W25Q128JV");
    test_judges();
    kw_sweep_verdict();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

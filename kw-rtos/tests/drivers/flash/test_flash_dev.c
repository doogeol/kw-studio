/* Host test of driver spi_nor as the driver core uses it: the devices of the devicetree from the first probe on, chips that
 * are absent, busy or dead, time limits, the lock of the bus, suspend and resume, a controller that fails at any place, a
 * part that only the board knows. The kernel stand-in, one thread.
 *
 * The same source runs for a base description and for two derived ones: another maker's chip, a controller with one line. */
#include <stdio.h>
#include <string.h>
#include <kw/drivers/flash.h>
#include <kw/guard.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "nor_world.h"
#if SPI_WORLD_IS_Q(0)
#define spi_hw spi_q                            /* the checks look at spi0, which is an xqspi: what both models have has one name */
#endif

/* The driver is compiled here, to count and to refuse the lock of the bus, and to let something happen while a thread
 * sleeps with the bus free, as an erase does. */
static uint32_t locks, unlocks, refuse;         /* refuse: the n-th lock from now fails */
static void (*meanwhile)(void);                 /* what another thread does in such a sleep; not called by its own sleeps */
static const struct kw_device *leaves;          /* is suspended while the caller waits for the lock */
static void (*in_front)(void);                 /* what another thread does while the caller waits for the lock, once */
static int counted_lock(const struct kw_device *bus)
{
    void (*first)(void) = in_front;

    in_front = NULL;
    if (first != NULL)
        first();
    locks++;
    if (refuse != 0u && --refuse == 0u)
        return KW_EISR;
    if (leaves != NULL)
        leaves->state->state = KW_DEV_SUSPENDED;
    return kw_spi_lock(bus);
}
static void counted_unlock(const struct kw_device *bus) { unlocks++; kw_spi_unlock(bus); }
static void watched_sleep(uint32_t us)
{
    void (*other)(void) = meanwhile;

    kw_drv_sleep(us);
    if (!nor_buses_free())
        return;
    if (other != NULL) {
        meanwhile = NULL;
        other();
        if (meanwhile == NULL)
            meanwhile = other;
    }
}
#define kw_spi_lock   counted_lock
#define kw_spi_unlock counted_unlock
#define kw_drv_sleep  watched_sleep
#ifdef FLASH_DEFECT                             /* a negative control: the copy with a planted defect (flash.cmake) */
#include "spi_nor_defect.c"
#else
#include "../../../drivers/flash/spi_nor.c"
#endif
#undef kw_spi_lock
#undef kw_spi_unlock
#undef kw_drv_sleep

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 60) \
        printf("FAIL %s:%d %s   [%s]\n", __FILE__, __LINE__, #c, kw_sim_last_violation()); } } while (0)

/* ---- a part that only this board knows: what a file boards/<board>/nor_parts.c holds ------------------- */
const struct spi_nor_part kw_board_nor_parts[] = { { { 0x1F, 0x86, 0x01 }, 0xC0, NOR_FAMILY_BOARD | 0, 0 } };
const uint32_t kw_board_nor_nparts = 1;
const struct spi_nor_family kw_board_nor_families[] = { { .t_w = 15, .t_pp = 3, .t_4k = 40, .mhz = 50 } };

/* ---- the world ----------------------------------------------------------------------------------------- */
static struct nor_chip second, third, fourth;
static uint8_t second_array[1 << 18], third_array[1 << 22], fourth_array[1 << 23];
static uint8_t a[9000], b[9000];

static const struct spi_nor_cfg *cfg0(void) { return kw_dev_nor0.cfg; }
/* The chip that the description of nor0 stands for. */
static const char *fitted(void) { return cfg0()->part == KW_NOR_P25Q32SH ? "P25Q32SH" : "W25Q32JV"; }

static void chip(struct nor_chip *c, const char *name, uint8_t *array)
{
    const struct kw_sim_model_cfg cfg = { .param = { nor_chip_find(name) }, .link = { array } };

    nor_chip_init(c, &kw_sim_host_env, &cfg);
}

/* All devices of the devicetree in their first state; nor0 at spi0/0, nor1 at spi0/1, nor2 at spi1/0, nor3 at spi3/0. */
static void world(const char *name)
{
    uint32_t i;

    nor_world(&kw_dev_spi0, nor_chip_find(name));
    chip(&second, "old-256K", second_array);
    chip(&third, "MX25L3233F", third_array);
    chip(&fourth, "GD25Q64H", fourth_array);
    spi_world_attach(0, 1, &second.pins);
    spi_world_attach(1, 0, &third.pins);
    spi_world_attach(2, 0, NULL);
    spi_world_attach(3, 0, &fourth.pins);
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof *kw_devices[i]->state);
#if KW_DT_CLASS_DMA > 0
    spi_world_unclaim();                                    /* nor_world() has probed the controllers already */
#endif
    locks = unlocks = refuse = 0;
}
/* The same with the controllers ready, for tests that start `nor` alone. */
static void alone(const char *name)
{
    world(name);
    kw_dev_spi0.state->state = kw_dev_spi1.state->state = kw_dev_spi2.state->state = kw_dev_spi3.state->state = KW_DEV_READY;
}
#if !KW_CFG_SPI_NOR_READ_ONLY
static int open0(uint32_t reg) { return kw_flash_sec_unlock(&kw_dev_nor0, reg, KW_FLASH_SEC_KEY(reg)); }
#endif
static struct spi_nor_data *data0(void) { return kw_dev_nor0.data; }
static void ready(const char *name)
{
    world(name);
    CHECK(kw_dev_init(0) == 0 && kw_dev_init(1) == 0 && kw_dev_is_ready(&kw_dev_nor0));
    memset(nor_hw.count, 0, sizeof nor_hw.count);
    locks = unlocks = 0;
}
#define CLEAN() CHECK(kw_sim_violations == 0u && locks == unlocks && nor_buses_free())

/* ---- probe --------------------------------------------------------------------------------------------- */
static void test_probe(void)
{
    struct kw_flash_info fi;
    struct kw_storage_geometry g;
    struct kw_flash_prot q = { { 0u, 1u }, { 0u, 0u }, 0, 0, 0, 0 };
    const uint32_t ro = KW_CFG_SPI_NOR_READ_ONLY;           /* such an image never sets the quad enable bit */
    uint32_t lines = SPI_WORLD_LINES, four = ro != 0u ? 2u : 4u;

    lines = lines > four ? four : lines;
    ready(fitted());
    CHECK(kw_flash_info(&kw_dev_nor0, &fi) == KW_OK && fi.size == 0x400000u && fi.part == nor_hw.p->kw_part && fi.lines_rd == lines && fi.lines_wr == (ro != 0u ? 1u : lines));
    CHECK(kw_flash_geometry(&kw_dev_nor0, &g) == KW_OK && g.unit == 1u && g.count == 0x400000u && g.erase_units == 4096u && g.flags == (KW_STORAGE_F_AND_WRITE | (ro != 0u ? KW_STORAGE_F_READ_ONLY : 0u)));
    CHECK(kw_flash_info(&kw_dev_nor1, &fi) == KW_OK && fi.size == 262144u && fi.caps == KW_FLASH_CAP_UNKNOWN && fi.ms_erase_4k == 40u);
    CHECK(kw_flash_geometry(&kw_dev_nor1, &g) == KW_OK && g.count == 262144u);
    CHECK(kw_flash_info(&kw_dev_nor2, &fi) == KW_OK && fi.part == KW_NOR_MX25L3233F && fi.lines_rd == 1u);
    CHECK(kw_flash_geometry(&kw_dev_nor2, &g) == KW_OK && g.flags == (KW_STORAGE_F_AND_WRITE | KW_STORAGE_F_READ_ONLY));
    CHECK(kw_flash_info(&kw_dev_nor3, &fi) == KW_OK && fi.part == KW_NOR_GD25Q64H && fi.lines_rd == four);
#if !KW_CFG_SPI_NOR_READ_ONLY
    CHECK(kw_flash_protection(&kw_dev_nor3, &q) == KW_OK && q.hit == 1u && q.range.off == 0u && q.range.len == 0x100000u);   /* at every start */
#else
    (void)q;
#endif
    CHECK(kw_dev_find("nor0") == &kw_dev_nor0 && sizeof(struct kw_flash_info) == 24u && sizeof(struct spi_nor_family) == 16u);
    /* Suspend wins the bus while a reader waits for a consistent snapshot. */
    leaves = &kw_dev_nor0;
    CHECK(kw_flash_info(&kw_dev_nor0, &fi) == KW_ENODEV);
    kw_dev_nor0.state->state = KW_DEV_READY;
    CHECK(kw_flash_geometry(&kw_dev_nor0, &g) == KW_ENODEV);
    kw_dev_nor0.state->state = KW_DEV_READY;
    leaves = NULL;
    CLEAN();
}

/* No chip: refused after one ID and one status read, without waiting. */
static void test_absent(void)
{
    uint64_t t0;

    world(fitted());
    nor_hw.absent = 1;                                      /* nobody drives the line: ones */
    t0 = kw_sim_time_us();
    CHECK(kw_dev_init(0) == 0 && kw_dev_init(1) == 0);      /* not fitted is no failure */
    CHECK(kw_dev_state(&kw_dev_nor0) == KW_DEV_FAILED && kw_dev_error(&kw_dev_nor0) == KW_ENODEV && kw_dev_is_ready(&kw_dev_nor1));
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 1u) == KW_ENODEV && kw_flash_info(&kw_dev_nor0, &(struct kw_flash_info){ 0 }) == KW_ENODEV);
    CHECK(kw_flash_geometry(&kw_dev_nor0, &(struct kw_storage_geometry){ 0 }) == KW_ENODEV);
    CHECK(kw_sim_time_us() - t0 < 100000u);
    CLEAN();
    alone(fitted());                                        /* cycles: FFh FFh, ID, status; zeros: the ID once more */
    nor_hw.absent = 1;
    CHECK(nor_start_() == KW_ENODEV && spi_hw[0].selects == 3u + 2u * KW_CFG_SPI_NOR_SOFT_RESET);
    alone(fitted());
    nor_hw.absent = 2;
    CHECK(nor_start_() == KW_ENODEV && spi_hw[0].selects == 4u + 2u * KW_CFG_SPI_NOR_SOFT_RESET);
    CLEAN();
}

static void now_idle(void *arg) { ((struct nor_chip *)arg)->busy_until = 0; }

static void test_busy_at_probe(void)
{
    static const uint32_t busy[2] = { 30000u, 1200000u };
    uint32_t i, n, ok = 0;
    uint64_t t0;
    int r;

    for (i = 0; i < 2u; i++) {                              /* an erase of whoever ran before; the ID reads as ones */
        alone(fitted());
        nor_hw.busy_until = busy[i];
        CHECK(nor_start_() == KW_OK && (KW_CFG_SPI_NOR_SOFT_RESET || kw_sim_time_us() >= busy[i]) && nor_priv.id[2] == 0x16u);
        CLEAN();
    }
    for (n = 1; n < 90u; n++) {                             /* it ends at any moment of the probe */
        alone(fitted());
        nor_hw.busy_until = 100000000u;
        kw_sim_at_access(n, now_idle, &nor_hw);
        r = nor_start_();
        CHECK(r == KW_OK);
        ok += r == KW_OK;
        kw_sim_at_access(1000000u, now_idle, &nor_hw);
    }
    CHECK(ok == 89u);
    world(fitted());                                        /* it never ends: a failure, not "not fitted" */
    nor_hw.dead_busy = 1;
    t0 = kw_sim_time_us();
    CHECK(kw_dev_init(0) == 0 && kw_dev_init(1) == 1);
    CHECK(kw_dev_state(&kw_dev_nor0) == KW_DEV_FAILED && kw_dev_error(&kw_dev_nor0) == KW_ETIMEOUT && kw_sim_time_us() - t0 >= 10000u * cfg0()->erase_ms);
    CLEAN();
}

/* ---- wrong use ------------------------------------------------------------------------------------------ */
static void test_arguments(void)
{
    const uint32_t size = 0x400000u;
    uint32_t cycles;

    ready(fitted());
    cycles = nor_hw.cycles;
    CHECK(kw_flash_read(&kw_dev_nor0, size, b, 1u) == KW_EINVAL && kw_flash_read(&kw_dev_nor0, size - 1u, b, 2u) == KW_EINVAL);
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 0u) == KW_EINVAL && kw_flash_read(&kw_dev_nor0, 0u, NULL, 1u) == KW_EINVAL);
    CHECK(kw_flash_read(&kw_dev_nor0, 16u, b, 0xFFFFFFF8u) == KW_EINVAL && kw_flash_read(&kw_dev_nor0, 0xFFFFFFFFu, b, 1u) == KW_EINVAL);
#if !KW_CFG_SPI_NOR_READ_ONLY
    CHECK(kw_flash_write(&kw_dev_nor0, size - 1u, a, 2u) == KW_EINVAL && kw_flash_write(&kw_dev_nor0, 0u, a, 0u) == KW_EINVAL && kw_flash_write(&kw_dev_nor0, 0u, NULL, 4u) == KW_EINVAL);
    CHECK(kw_flash_erase(&kw_dev_nor0, 100u, 4096u) == KW_EINVAL && kw_flash_erase(&kw_dev_nor0, 0u, 100u) == KW_EINVAL && kw_flash_erase(&kw_dev_nor0, 0u, 0u) == KW_EINVAL);
    CHECK(kw_flash_erase(&kw_dev_nor0, size, 4096u) == KW_EINVAL && kw_flash_protection(&kw_dev_nor0, NULL) == KW_EINVAL);
#endif
    CHECK(nor_hw.cycles == cycles && locks == 0u);
    /* A read-only device: it is asked, but not written; its protection may change. */
    cycles = third.cycles;
#if !KW_CFG_SPI_NOR_READ_ONLY
    CHECK(kw_flash_write(&kw_dev_nor2, 0u, a, 4u) == KW_EPERM && kw_flash_erase(&kw_dev_nor2, 0u, 4096u) == KW_EPERM);
    CHECK(kw_flash_sec_write(&kw_dev_nor2, 0u, a, 4u) == KW_EPERM && kw_flash_sec_erase(&kw_dev_nor2, 0u, 512u) == KW_EPERM);
    CHECK(kw_flash_sec_unlock(&kw_dev_nor2, 0u, KW_FLASH_SEC_KEY(0u)) == KW_EPERM);
    CHECK(third.cycles == cycles);
    CHECK(kw_flash_seal(&kw_dev_nor2, KW_FLASH_SEAL_SEC(0), KW_FLASH_SEAL_KEY(KW_FLASH_SEAL_SEC(0))) == KW_EPERM && third.cycles == cycles);
    CHECK(kw_flash_protect(&kw_dev_nor2, &(struct kw_flash_range){ 0x200000u, 0x200000u }, KW_FLASH_PROT_STORED) == KW_OK && nor_chip_protected(&third, 0x200000u, 1u));
#else
    CHECK(kw_flash_write(&kw_dev_nor0, 0u, a, 4u) == KW_ENOTSUP && kw_flash_erase(&kw_dev_nor0, 0u, 4096u) == KW_ENOTSUP);
    CHECK(kw_flash_protect(&kw_dev_nor0, &(struct kw_flash_range){ 0u, 0u }, KW_FLASH_PROT_STORED) == KW_ENOTSUP);
    CHECK(kw_flash_seal(&kw_dev_nor0, KW_FLASH_SEAL_SR_POWER, KW_FLASH_SEAL_KEY(KW_FLASH_SEAL_SR_POWER)) == KW_ENOTSUP);
    CHECK(kw_flash_sec_write(&kw_dev_nor0, 0u, a, 4u) == KW_ENOTSUP && kw_flash_sec_erase(&kw_dev_nor0, 0u, 256u) == KW_ENOTSUP);
    CHECK(kw_flash_sec_unlock(&kw_dev_nor0, 0u, KW_FLASH_SEC_KEY(0u)) == KW_ENOTSUP);
    CHECK(third.cycles == cycles);
#endif
    CHECK(kw_flash_cmd(&kw_dev_nor2, &(struct kw_flash_cmd){ .opcode = 0x9F, .data = b, .len = 3u }) == KW_OK && b[0] == 0xC2 && b[2] == 0x16);
    CHECK(kw_flash_cmd(&kw_dev_nor2, &(struct kw_flash_cmd){ .opcode = 0x9F, .data = b, .len = 3u, .flags = KW_FLASH_CMD_WREN }) == KW_EPERM);
    CHECK(kw_flash_sec_read(&kw_dev_nor2, 0u, b, 16u) == KW_OK && b[0] == 0xFF && third.otp_mode == 0u);
    CLEAN();
}

#if KW_CFG_SPI_NOR_READ_ONLY
static void test_read_only_image(void)
{
    struct kw_flash_prot q = { { 0u, 1u }, { 0u, 0u }, 0, 0, 0, 0 };
    uint8_t v;

    ready(fitted());
    CHECK(nor_hw.sr_writes == 0u && fourth.sr_writes == 0u);        /* neither quad enable nor the protected range */
    CHECK(kw_flash_sreg(&kw_dev_nor0, 1u, 0u, &v) == KW_OK && v == 0u && kw_flash_sreg(&kw_dev_nor0, 3u, 0x2020u, &v) == KW_ENOTSUP);
    CHECK(kw_flash_protection(&kw_dev_nor0, &q) == KW_OK && q.hit == 0u && kw_flash_uid(&kw_dev_nor0, b, 16u) == KW_OK);
    CLEAN();
}
#else
/* ---- time limits ---------------------------------------------------------------------------------------- */
static void test_time(void)
{
    uint64_t t0;
    uint32_t polls;

    ready(fitted());
    nor_hw.t_pp = 60000000u;                                /* never ends; the data sheet allows 3 ms */
    t0 = kw_sim_time_us();
    CHECK(kw_flash_write(&kw_dev_nor0, 0u, a, 4u) == KW_ETIMEOUT && kw_sim_time_us() - t0 >= 3000u && kw_sim_time_us() - t0 < 60000u);
    polls = nor_hw.count[0x05];
    CHECK(polls <= 2u + 10u + 5u);
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 4u) == KW_ETIMEOUT && nor_hw.count[0x05] == polls + 1u);  /* one look, no data */
    CHECK(nor_hw.count[0xEB] + nor_hw.count[0x0B] == 0u);
    CLEAN();

    /* The limit of the node: 40 ms, and the erase takes 45. */
    ready(fitted());
    memset(second_array, 0x11, sizeof second_array);
    second.t_4k = 45000u;
    t0 = kw_sim_time_us();
    CHECK(kw_flash_erase(&kw_dev_nor1, 0u, 4096u) == ((kw_sim_time_us() - t0) < 45000u ? KW_ETIMEOUT : KW_OK));
    second.busy_until = kw_sim_time_us() + 5000u;
    ((struct spi_nor_data *)kw_dev_nor1.data)->state |= NOR_ST_BUSY;
    memset(second.count, 0, sizeof second.count);
    CHECK(kw_flash_read(&kw_dev_nor1, 0x8000u, b, 4u) == KW_ETIMEOUT && second.count[0x05] == 1u && second.count[0x03] == 0u);
    kw_sim_time_advance(10000);
    CHECK(kw_flash_read(&kw_dev_nor1, 0x8000u, b, 4u) == KW_OK && b[0] == 0x11);
    CLEAN();
}

/* ---- the lock of the bus --------------------------------------------------------------------------------- */
static void test_locks(void)
{
    uint32_t i, polls;

    ready(fitted());
    for (i = 0; i < sizeof a; i++)
        a[i] = (uint8_t)(i * 7u + (i >> 8));
    CHECK(kw_flash_read(&kw_dev_nor0, 3u, b, sizeof b) == KW_OK && locks == 1u && spi_hw[0].selects > 0u);
    locks = unlocks = 0;
    CHECK(kw_flash_write(&kw_dev_nor0, 0x20F00u, a, 0x100u + 4096u + 1u) == KW_OK && locks == 3u);      /* 256, 4096, 1 */
    CHECK(kw_flash_read(&kw_dev_nor0, 0x20F00u, b, 0x100u + 4096u + 1u) == KW_OK && memcmp(a, b, 0x100u + 4096u + 1u) == 0);
    /* 3 x 64 KiB, 2 x 4 KiB. Where the caller cannot sleep: one lock for each. */
    locks = unlocks = 0;
    kw_stub_reset();                                        /* as before the scheduler */
    CHECK(kw_flash_erase(&kw_dev_nor0, 0x20000u, 0x32000u) == KW_OK && locks == 5u);
    kw_stub_start();
    locks = unlocks = 0;
    polls = nor_hw.count[0x05];
    CHECK(kw_flash_erase(&kw_dev_nor0, 0x20000u, 0x32000u) == KW_OK);
    /* A thread: one more for every look at the chip while it works. Three more status reads of
     * each piece are for the protection (two) and for the write enable. */
    CHECK(locks == 5u + (nor_hw.count[0x05] - polls - 15u) && nor_hw.count[0x05] - polls >= 20u);
    CLEAN();
    /* The bus is not granted a second time: the operation ends with that result and does not release what it lacks. */
    locks = unlocks = 0;
    refuse = 2;
    CHECK(kw_flash_erase(&kw_dev_nor0, 0u, 0x20000u) == KW_EISR && locks == 2u && unlocks == 1u && nor_buses_free());
    refuse = 1;
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 1u) == KW_EISR && unlocks == 1u);
    /* The same between two pieces, where the bus is given to others: of a write, and of an erase by a caller that cannot
     * sleep (else the second lock is the one inside a piece). */
    kw_sim_time_advance(1000000);
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 1u) == KW_OK);
    locks = unlocks = 0;
    refuse = 2;
    CHECK(kw_flash_write(&kw_dev_nor0, 0x20F00u, a, 0x200u) == KW_EISR && locks == 2u && unlocks == 1u && nor_buses_free());
    kw_stub_reset();
    locks = unlocks = 0;
    refuse = 2;
    CHECK(kw_flash_erase(&kw_dev_nor0, 0u, 0x20000u) == KW_EISR && locks == 2u && unlocks == 1u && nor_buses_free());
    kw_stub_start();
    locks = unlocks = 0;
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 1u) == KW_OK);
    CLEAN();
    /* 256 bytes: one chip-select cycle, no status read, no copy. */
    memset(nor_hw.count, 0, sizeof nor_hw.count);
    i = spi_hw[0].selects;
    CHECK(kw_flash_read(&kw_dev_nor0, 0x1000u, b, 256u) == KW_OK && spi_hw[0].selects == i + 1u && nor_hw.count[0x05] == 0u);
    if (SPI_WORLD_LINES == 4u) {
        spi_hw[0].clocks = 0;
        CHECK(kw_flash_read(&kw_dev_nor0, 0x1000u, b, 256u) == KW_OK && spi_hw[0].clocks == 532u);
    }
}

/* ---- an erase and the others -------------------------------------------------------------------------------- */
static uint64_t started;
static uint32_t slept(void) { return (uint32_t)(kw_sim_time_us() - started); }
static void begin_time(void) { started = kw_sim_time_us(); }
static uint32_t in_step(void) { return data0()->begun == data0()->ended && (data0()->state & NOR_ST_ERASE) == 0u; }

/* An erase whose thread is gone: the chip works, nobody waits for it. */
static void orphan(void)
{
    refuse = 2u;                                            /* the lock behind the first sleep */
    CHECK(kw_flash_erase(&kw_dev_nor0, 0x30000u, 0x10000u) == KW_EISR && !in_step() && nor_chip_busy(&nor_hw));
}

/* An erase may last as long as the data sheet says, and no longer. */
static void test_erase_time(void)
{
    static const uint32_t len[2] = { 0x1000u, 0x10000u };
    uint32_t i, limit;

    for (i = 0; i < 2u; i++) {
        ready(fitted());
        limit = (i == 0u ? nor_ms_4k(&kw_dev_nor0) : data0()->fam->t_64k * 100u) * 1000u;
        nor_hw.t_4k = nor_hw.t_64k = limit - 1000u;
        CHECK(kw_flash_erase(&kw_dev_nor0, 0x20000u, len[i]) == KW_OK && in_step());
        nor_hw.t_4k = nor_hw.t_64k = 600000000u;
        begin_time();
        CHECK(kw_flash_erase(&kw_dev_nor0, 0x20000u, len[i]) == KW_ETIMEOUT && in_step());
        CHECK(slept() >= limit && slept() < limit + limit / 2u + 20000u);
        begin_time();                                       /* the next one looks once */
        CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 4u) == KW_ETIMEOUT && slept() < 1000u);
        nor_hw.busy_until = 0u;
        CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 4u) == KW_OK);
        CLEAN();
    }
}

/* The slowest erase command of the chip in microseconds, by its table. */
static uint32_t slowest_us(void)
{
    const struct spi_nor_family *f = data0()->fam;
    uint32_t block = f->t_64k * 100000u, whole = (f->misc & NOR_M_FASTCE) != 0u ? 1000000u : 0u;

    return block > whole ? block : whole;
}

/* Whoever waits for an erase that nobody else waits for gives up in the end; so does the suspend. */
static void enough(void)
{
    if (slept() > 4u * nor_patience(&kw_dev_nor0) * 1000u)
        nor_hw.busy_until = 0u;                             /* the wait has no end: the test shall have one */
}
static void test_orphan(void)
{
    uint32_t i, limit;

    /* Ten times the longest erase of the chip: one that is slower than its data sheet, but ends, is waited for. */
    ready(fitted());
    limit = slowest_us();
    nor_hw.t_64k = 5u * limit;
    orphan();
    begin_time();
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 4u) == KW_OK && slept() > 4u * limit && in_step());
    locks = unlocks;
    CLEAN();

    for (i = 0; i < 2u; i++) {
        ready(fitted());
        limit = 10u * slowest_us();
        CHECK(nor_patience(&kw_dev_nor0) * 1000u == limit);
        nor_hw.t_64k = 600000000u;
        orphan();
        meanwhile = enough;
        begin_time();
        if (i == 0u) {
            CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 4u) == KW_ETIMEOUT && in_step());
            CHECK(slept() >= limit && slept() <= 2u * limit + limit / 10u);         /* a sleep takes up to twice its time */
            begin_time();
            CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 4u) == KW_ETIMEOUT && slept() < 1000u);
            nor_hw.busy_until = 0u;
        } else {
            CHECK(kw_pm_suspend() == KW_OK && nor_chip_busy(&nor_hw));
            CHECK(slept() >= limit && slept() <= 2u * limit + limit / 10u);
            nor_hw.busy_until = 0u;
            CHECK(kw_pm_resume() == 0 && in_step());        /* the new start of the chip ends that erase */
        }
        meanwhile = NULL;
        nor_hw.t_64k = 5000u;
        CHECK(kw_flash_erase(&kw_dev_nor0, 0x20000u, 0x10000u) == KW_OK && in_step());
        CHECK(kw_flash_read(&kw_dev_nor0, 0x20000u, b, 4u) == KW_OK && b[0] == 0xFFu);
        locks = unlocks;                                    /* the lock that was refused */
        CLEAN();
    }
    /* An erase that does end: the suspend waits for it. */
    ready(fitted());
    nor_hw.t_64k = 90000u;
    orphan();
    CHECK(kw_pm_suspend() == KW_OK && !nor_chip_busy(&nor_hw) && in_step() && kw_pm_resume() == 0);
}

/* One erase after the other, each in good health: the patience of a waiter is for one of them. */
static uint32_t more;
static void next_erase(void)
{
    if (more == 0u || slept() % 8u == 7u)
        return;
    nor_hw.busy_until = 0u;
    if (--more != 0u) {
        refuse = 2u;
        CHECK(kw_flash_erase(&kw_dev_nor0, 0x40000u, 0x1000u) == KW_EISR);
    }
}
/* Another caller finishes the first erase and completes enough more to wrap an eight-bit counter. */
static void overtake(void)
{
    uint32_t i;

    for (i = 0u; i < more; i++)
        CHECK(kw_flash_erase(&kw_dev_nor0, 0x40000u, 0x1000u) == KW_OK);
}

static void test_many_erases(void)
{
    ready(fitted());
    nor_hw.t_4k = 100u;
    for (more = 255u; more <= 256u; more++) {
        meanwhile = overtake;
        CHECK(kw_flash_erase(&kw_dev_nor0, 0x30000u, 0x1000u) == KW_EIO && in_step());
        meanwhile = NULL;
    }
    CLEAN();
    ready(fitted());
    nor_hw.t_4k = nor_hw.t_64k = nor_ms_4k(&kw_dev_nor0) * 1000u;
    more = nor_patience(&kw_dev_nor0) + 100u;               /* a waiter counts one millisecond for each look */
    orphan();
    begin_time();
    meanwhile = next_erase;
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 4u) == KW_OK && more == 0u);
    meanwhile = NULL;
    CHECK(in_step());
    locks = unlocks;                                        /* those that were refused */
    CLEAN();
}

/* Between two pieces somebody else has the chip; what was known before is asked again. */
static int other_result;
static void protect_the_rest(void)
{
    struct kw_flash_range r = { 0x200000u, 0x200000u };

    if ((data0()->state & NOR_ST_ERASE) != 0u && other_result == 1)
        other_result = kw_flash_protect(&kw_dev_nor0, &r, KW_FLASH_PROT_VOLATILE);
}
static void read_once(void)
{
    if ((data0()->state & NOR_ST_ERASE) != 0u && other_result == 1)
        other_result = kw_flash_read(&kw_dev_nor0, 0u, b, 4u);
}
static uint32_t lock_bit;
static void lock_the_second(void) { nor_hw.nv[1] |= (uint8_t)lock_bit; nor_hw.vv[1] |= (uint8_t)lock_bit; }
static uint32_t breaths;
static void count_breaths(void) { breaths += (data0()->state & NOR_ST_ERASE) == 0u; }
static void leave(void) { kw_dev_nor0.state->state = KW_DEV_SUSPENDED; }

/* The system sleeps while a thread waits for its erase, the chip does not come to an end, and the suspend gives up. Behind the
 * resume the thread is told that nobody has seen the end of its erase. */
static void sleep_and_wake(void)
{
    if ((data0()->state & NOR_ST_ERASE) == 0u || other_result != 1)
        return;
    other_result = kw_pm_suspend();
    CHECK(nor_chip_busy(&nor_hw));                          /* it gave up */
    nor_hw.busy_until = 0u;
    CHECK(kw_pm_resume() == 0);
}

/* The last gate in front of a register: a bit that can be set once and that the caller has not named. */
static void test_gate(void)
{
    uint8_t m[3] = { 0u, 0u, 0u };
    uint32_t n;

    ready(fitted());
    CHECK(kw_spi_lock(&kw_dev_spi0) == KW_OK);
    m[1] = (uint8_t)(1u << nor_hw.p->lb0);
    n = nor_hw.sr_writes;
    CHECK(nor_sr_set(&kw_dev_nor0, m, m, 1u, 0u) == KW_EPERM && nor_hw.sr_writes == n && nor_hw.one_time_sets == 0u);
    m[0] = NOR_SR1_LOCK;
    m[1] = 0u;
    CHECK(nor_sr_set(&kw_dev_nor0, m, m, 1u, (uint32_t)NOR_SR2_LOCK << 8) == KW_EPERM && nor_hw.sr_writes == n);
    kw_spi_unlock(&kw_dev_spi0);
    CLEAN();
}

static void test_between(void)
{
    const uint32_t first = 0x1F0000u;
    uint32_t cycles;

    ready(fitted());
    memset(nor_array + first, 0x55, 0x30000u);
    other_result = 1;
    meanwhile = protect_the_rest;                           /* its own sleeps are its own */
    CHECK(kw_flash_erase(&kw_dev_nor0, first, 0x30000u) == KW_EPROT && other_result == KW_OK);
    CHECK(nor_array[first] == 0xFFu && nor_array[first + 0xFFFFu] == 0xFFu && nor_array[first + 0x10000u] == 0x55u && in_step());
    meanwhile = NULL;
    CLEAN();
    ready(fitted());
    other_result = 1;
    nor_hw.t_64k = 600000000u;
    meanwhile = sleep_and_wake;
    CHECK(kw_flash_erase(&kw_dev_nor0, 0x20000u, 0x10000u) == KW_EIO && other_result == KW_OK && in_step());
    meanwhile = NULL;
    nor_hw.t_64k = 5000u;
    CHECK(kw_flash_erase(&kw_dev_nor0, 0x20000u, 0x10000u) == KW_OK);
    CLEAN();
    /* Security registers: another caller locks the second one and writes nothing: the permission was for one erase of the first. */
    if ((data0()->fam->sec & NOR_SEC_OTP) == 0u) {
        const uint32_t size = 1u << (data0()->fam->sec >> 4);

        ready(fitted());
        lock_bit = 2u << nor_hw.p->lb0;
        CHECK(open0(1u) == KW_OK && kw_flash_sec_write(&kw_dev_nor0, size, "b", 1u) == KW_OK && open0(0u) == KW_OK);
        meanwhile = lock_the_second;
        CHECK(kw_flash_sec_erase(&kw_dev_nor0, 0u, size) == KW_OK && kw_flash_sec_erase(&kw_dev_nor0, size, size) == KW_EPERM);
        meanwhile = NULL;
        CHECK(open0(1u) == KW_OK && kw_flash_sec_erase(&kw_dev_nor0, size, size) == KW_EPROT);
        CHECK(kw_flash_sec_read(&kw_dev_nor0, size, b, 1u) == KW_OK && b[0] == (uint8_t)'b');
        CLEAN();
    }
    /* The erase waits a moment for whoever has asked for the chip, and for nobody else. */
    ready(fitted());
    other_result = 1;
    meanwhile = read_once;
    CHECK(kw_flash_erase(&kw_dev_nor0, 0x20000u, 0x10000u) == KW_OK && other_result == KW_OK);
    meanwhile = count_breaths;
    breaths = 0;
    CHECK(kw_flash_erase(&kw_dev_nor0, 0x20000u, 0x20000u) == KW_OK && breaths == 0u);
    orphan();                                               /* somebody asks, and another one goes on with an erase */
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 4u) == KW_OK && (data0()->state & NOR_ST_ASKED) != 0u);
    CHECK(kw_flash_write(&kw_dev_nor0, 0x20F00u, a, 0x200u) == KW_OK && breaths == 1u && (data0()->state & NOR_ST_ASKED) == 0u);
    meanwhile = NULL;
    /* The device leaves while its erase runs: the thread is told so and sends nothing more. */
    ready(fitted());
    meanwhile = leave;
    nor_hw.t_64k = 50000u;
    cycles = nor_hw.count[0xD8];
    begin_time();
    CHECK(kw_flash_erase(&kw_dev_nor0, 0x20000u, 0x20000u) == KW_ENODEV && nor_hw.count[0xD8] == cycles + 1u && slept() < 10000u);
    meanwhile = NULL;
    kw_dev_nor0.state->state = KW_DEV_READY;
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 4u) == KW_OK && in_step());
    cycles = nor_hw.cycles;
    leaves = &kw_dev_nor0;                                  /* or it left before the bus was granted */
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 4u) == KW_ENODEV && nor_hw.cycles == cycles);
    leaves = NULL;
    kw_dev_nor0.state->state = KW_DEV_READY;
    CLEAN();
}

/* ---- suspend and resume ----------------------------------------------------------------------------------- */
static void test_power(void)
{
    struct kw_flash_range r = { 0u, 0x400000u };
    struct kw_flash_prot q = { { 0u, 1u }, { 0u, 0u }, 0, 0, 0, 0 };
    uint32_t cycles;

    ready(fitted());
    CHECK(kw_flash_write(&kw_dev_nor0, 0x5000u, "kept", 4u) == KW_OK && kw_flash_protect(&kw_dev_nor0, &r, KW_FLASH_PROT_VOLATILE) == KW_OK);
    CHECK(kw_pm_suspend() == KW_OK);
    cycles = nor_hw.cycles;
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 1u) == KW_ENODEV && kw_flash_write(&kw_dev_nor0, 0u, a, 1u) == KW_ENODEV && kw_flash_protection(&kw_dev_nor0, &q) == KW_ENODEV);
    CHECK(kw_flash_uid(&kw_dev_nor0, b, 16u) == KW_ENODEV && nor_hw.cycles == cycles);
    nor_chip_power_cycle(&nor_hw);
    nor_chip_power_cycle(&fourth);
    CHECK(kw_pm_resume() == 0 && kw_flash_read(&kw_dev_nor0, 0x5000u, b, 4u) == KW_OK && memcmp(b, "kept", 4) == 0);
    CHECK(kw_flash_protection(&kw_dev_nor0, &q) == KW_OK && q.hit == 0u);           /* a new start of the chip: the stored setting */
    q.ask = (struct kw_flash_range){ 0u, 1u };
    CHECK(kw_flash_protection(&kw_dev_nor3, &q) == KW_OK && q.hit == 1u);           /* kw,protect-at-start */
    CHECK(kw_pm_suspend() == KW_OK);
    nor_hw.dead_busy = 1;                                                           /* it does not come back */
    CHECK(kw_pm_resume() == 1 && kw_flash_read(&kw_dev_nor0, 0u, b, 1u) == KW_ENODEV);
    CLEAN();
    /* Suspend and remove wait for the piece that runs, by taking the lock of the bus. */
    ready(fitted());
    ((struct kw_spi_bus *)kw_dev_spi0.data)->lock.owner = (kw_thread_t *)&nor_hw;
    kw_dev_nor0.state->state = KW_DEV_STOPPING;             /* what the driver core does */
    CHECK(kw_drv_spi_nor.suspend(&kw_dev_nor0) == KW_OK && ((struct kw_spi_bus *)kw_dev_spi0.data)->lock.owner == NULL);
    ((struct kw_spi_bus *)kw_dev_spi0.data)->lock.owner = (kw_thread_t *)&nor_hw;
    kw_drv_spi_nor.remove(&kw_dev_nor0);
    CHECK(((struct kw_spi_bus *)kw_dev_spi0.data)->lock.owner == NULL);
    kw_dev_nor0.state->state = KW_DEV_READY;
    CLEAN();
}

/* The system sleeps while somebody waits for the chip, and wakes with half as large a one in its place. What was right for the
 * first is asked again for the second: nothing gets as far as the last check, whose trip would end all writes (kw/guard.h). */
static void other_chip(void)
{
    CHECK(kw_pm_suspend() == KW_OK);
    nor_hw.size = 0x200000u;
    CHECK(kw_pm_resume() == 0 && data0()->size == (KW_CFG_SPI_NOR_SFDP ? 0x200000u : 0x400000u));
}
static void test_exchanged(void)
{
    struct kw_flash_info fi;
    uint32_t i, writes;

    for (i = 0; i < 3u && KW_CFG_SPI_NOR_SFDP; i++) {
        ready(fitted());
        writes = nor_hw.writes;
        in_front = other_chip;
        if (i == 0u)
            CHECK(kw_flash_read(&kw_dev_nor0, 0x300000u, b, 4u) == KW_EINVAL);
        else if (i == 1u)
            CHECK(kw_flash_write(&kw_dev_nor0, 0x100000u, a, 4u) == KW_EPERM);
        else
            CHECK(kw_flash_erase(&kw_dev_nor0, 0x300000u, 0x10000u) == KW_EPERM);
        CHECK(kw_flash_info(&kw_dev_nor0, &fi) == KW_OK && fi.size == 0x200000u && (fi.caps & KW_FLASH_CAP_SIZE_DOUBT) != 0u);
        CHECK(in_front == NULL && nor_hw.writes == writes && kw_guard_seen[KW_GUARD_NOR_L4] == 0u && !kw_guard_latched());
        CLEAN();
    }
}

/* What happens to the device between two pieces of a long write or erase, once: the bus is free then. behind_it: the commands that
 * change the chip up to that moment. */
static void (*happens)(void);
static uint32_t behind_it;
static void once(void)
{
    void (*f)(void) = happens;

    happens = NULL;
    if (f != NULL) {
        f();
        behind_it = nor_hw.writes;
    }
}
static void another_driver_trips(void) { (void)kw_guard_trip(KW_GUARD_SITE_EMMC, 1u, 1u); }
static void slot_closes(void) { kw_guard_close(KW_DT_SLOT3_GUARD); }

/* A write (from a[], zeros) or an erase that cannot go on behind its first piece: it ends as `want`, and nothing more is sent. */
static void stops(void (*what)(void), int erase, uint32_t off, uint32_t len, int want)
{
    int r;

    ready(fitted());
    memset(nor_array, 0x55, 0x400000u);
    memset(a, 0, sizeof a);
    happens = what;
    meanwhile = once;
    data0()->state |= NOR_ST_ASKED;                         /* somebody waits for the chip: a write, too, lets him in */
    r = erase != 0 ? kw_flash_erase(&kw_dev_nor0, off, len) : kw_flash_write(&kw_dev_nor0, off, a, len);
    meanwhile = NULL;
    CHECK(r == want && happens == NULL && nor_hw.writes == behind_it);
    CHECK(nor_array[off] == (erase != 0 ? 0xFFu : 0u) && nor_array[off + len - 1u] == 0x55u);      /* it had begun */
    CLEAN();
}

/* The permission for a long write or erase holds for one piece: each one asks again. */
static void test_pieces(void)
{
    int erase;

    for (erase = 0; erase < 2; erase++) {
        const uint32_t len = erase != 0 ? 0x80000u : sizeof a;

        if (KW_CFG_SPI_NOR_SFDP) {
            stops(other_chip, erase, 0x100000u, len, KW_EPERM);     /* read-only now */
            CHECK(!kw_guard_latched());
            stops(other_chip, erase, 0x200000u - 0x10000u, 0x10000u + len, KW_EPERM);   /* the rest is not there any more: no trip */
            CHECK(!kw_guard_latched());
        }
#if KW_CFG_STORAGE_GUARD_LATCH
        stops(another_driver_trips, erase, 0x100000u, len, KW_EGUARD);
        memset(&kw_guard_record, 0, sizeof kw_guard_record);
#endif
        kw_guard_all_open = 0;
        CHECK(kw_guard_open(KW_DT_SLOT3_GUARD, KW_GUARD_KEY(KW_DT_SLOT3_GUARD)) == KW_OK);
        stops(slot_closes, erase, 0x20000u, erase != 0 ? 0x70000u : len, KW_EPERM);
        kw_guard_all_open = 1;
    }
#if KW_CFG_STORAGE_GUARD_LATCH
    for (erase = 0; erase < 5; erase++) {                   /* the trip comes while the caller waits for the bus */
        struct kw_flash_range q = { 0x200000u, 0x200000u };
        uint8_t v;
        int r;

        ready(fitted());
        in_front = another_driver_trips;
        behind_it = nor_hw.writes;
        r = erase == 0 ? kw_flash_write(&kw_dev_nor0, 0x100000u, a, 4u) : erase == 1 ? kw_flash_erase(&kw_dev_nor0, 0x100000u, 4096u) :
            erase == 2 ? kw_flash_protect(&kw_dev_nor0, &q, KW_FLASH_PROT_STORED) :
            erase == 3 ? kw_flash_sreg(&kw_dev_nor0, 1u, 0x0404u, &v) : kw_flash_sreg(&kw_dev_nor0, 3u, 0x6020u, &v);
        /* Bits of the protected range are not for kw_flash_sreg(): the trip is told first. */
        CHECK(r == KW_EGUARD && in_front == NULL && nor_hw.writes == behind_it);
        memset(&kw_guard_record, 0, sizeof kw_guard_record);
        CLEAN();
    }
#endif
}

/* ---- the controller fails at any place ------------------------------------------------------------------------ */
static int operation(uint32_t which)
{
    struct kw_flash_range r = { 0x200000u, 0x200000u };
    int r_;

    switch (which) {
    case 0: return kw_flash_read(&kw_dev_nor0, 0x1000u, b, 5u);
    case 1: return kw_flash_write(&kw_dev_nor0, 0x10FEu, a, 5u);
    case 2: return kw_flash_erase(&kw_dev_nor0, 0x1F000u, 0x11000u);
    case 3: return kw_flash_protect(&kw_dev_nor0, &r, KW_FLASH_PROT_STORED);
    case 4:
        r_ = open0(0u);
        return r_ == KW_OK ? kw_flash_sec_write(&kw_dev_nor0, 0xFCu, a, 4u) : r_;
    default:                                                /* a start, as by the driver core */
        kw_dev_nor0.state->state = KW_DEV_STARTING;
        r_ = kw_drv_spi_nor.probe(&kw_dev_nor0);
        kw_dev_nor0.state->state = KW_DEV_READY;
        return r_;
    }
}
static void test_fault_sweep(void)
{
    uint32_t which, how, n, total, step, bad = 0, runs = 0;
    uint64_t t0;
    int r;

    for (which = 0; which < 6u; which++) {
        ready(fitted());
        total = (uint32_t)kw_sim_access_count();
        CHECK(operation(which) == KW_OK);
        total = (uint32_t)kw_sim_access_count() - total;
        step = total / 60u + 1u;
        for (how = 0; how < 2u; how++) {
            for (n = 1; n <= total; n += step) {
                ready(fitted());
                kw_sim_at_access(n, how ? spi_world_freeze0 : spi_world_kill0, NULL);
                t0 = kw_sim_time_us();
                r = operation(which);
                bad += r != KW_OK;
                runs++;
                /* A result in bounded time (a dead bus reads as "busy", and a pause of 1 ms lasts two ticks), everybody else gets the bus, the chip can be suspended. */
                CHECK(kw_sim_time_us() - t0 < 20000u * cfg0()->erase_ms + 1000000u && locks == unlocks && nor_buses_free() && nor_hw.one_time_sets == 0u);
                kw_dev_nor0.state->state = KW_DEV_STOPPING;
                CHECK(r <= 0 && kw_drv_spi_nor.suspend(&kw_dev_nor0) == KW_OK);
                kw_dev_nor0.state->state = KW_DEV_READY;
            }
        }
    }
    CHECK(bad > runs / 2u);
}
#endif

/* ---- physical addresses that no partition covers --------------------------------------------------------------- */
#if !KW_CFG_SPI_NOR_READ_ONLY
static void unit_works(const struct kw_device *dev, const uint8_t *array, uint32_t at)
{
    static const uint8_t mark[4] = { 0x12, 0x34, 0x56, 0x78 };

    CHECK(kw_flash_write(dev, at, mark, 4u) == KW_OK && kw_flash_write(dev, at + 4092u, mark, 4u) == KW_OK);
    CHECK(kw_flash_read(dev, at, b, 4096u) == KW_OK && memcmp(b, mark, 4) == 0 && memcmp(b + 4092, mark, 4) == 0);
    CHECK(memcmp(array + at, mark, 4) == 0 && memcmp(array + at + 4092u, mark, 4) == 0);
    CHECK(kw_flash_erase(dev, at, 4096u) == KW_OK && array[at] == 0xFFu && array[at + 4095u] == 0xFFu);
}

/* A partition restricts whoever goes through it, and nobody else. The first and the last unit of the gap behind the partitions
 * of nor0, which ends with the chip, and of a chip that has none. */
static void test_gaps(void)
{
    ready(fitted());
    memset(nor_array, 0xFF, 0x400000u);
    memset(second_array, 0xFF, sizeof second_array);
    unit_works(&kw_dev_nor0, nor_array, 0x100000u);
    unit_works(&kw_dev_nor0, nor_array, 0x400000u - 4096u);
    unit_works(&kw_dev_nor1, second_array, 0u);
    unit_works(&kw_dev_nor1, second_array, sizeof second_array - 4096u);
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 4096u) == KW_OK && kw_flash_read(&kw_dev_nor0, 0xFF000u, b, 8192u) == KW_OK);
    CLEAN();
}
#endif

/* ---- a part of the board, options -------------------------------------------------------------------------------- */
static void test_board_part(void)
{
    struct kw_flash_info fi;

    alone("odd-mute");
    CHECK(nor_start_() == KW_EINVAL);                       /* its ID has no capacity code */
    nor_conf.size = 4u << 20;
    CHECK(nor_start_() == KW_OK && kw_flash_info(&nor, &fi) == KW_OK && fi.part == 0xC0u && fi.size == 4u << 20);
    CHECK(fi.lines_wr == 1u && fi.ms_erase_4k == 400u && nor_hw.count[0x5A] == 2u * KW_CFG_SPI_NOR_SFDP && kw_flash_read(&nor, 0u, b, 4u) == KW_OK);
#if !KW_CFG_SPI_NOR_READ_ONLY
    CHECK(kw_flash_erase(&nor, 0u, 0x10000u) == KW_OK && nor_hw.count[0x20] == 16u && kw_flash_write(&nor, 0u, a, 4u) == KW_OK);
#endif
    nor_conf.part = 0xC0u;
    CHECK(nor_start_() == KW_OK);
    CLEAN();
}

static uint32_t first_ops[8], nfirst;
static void record(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    static uint32_t selects;

    (void)arg; (void)width;
    /* The first byte that goes to DATA of an xspi, or the command of an xqspi: the same offset. */
    if (is_write && addr == KW_DT_SPI0_REG_BASE + 0x08u && spi_hw[0].selects != selects && nfirst < 8u) {
        selects = spi_hw[0].selects;
        first_ops[nfirst++] = value & 0xFFu;
    }
}
static void test_order(void)
{
    alone(fitted());
    nfirst = 0;
    kw_sim_watch(record, NULL);
    CHECK(nor_start_() == KW_OK);
    kw_sim_watch(NULL, NULL);
    if (KW_CFG_SPI_NOR_SOFT_RESET)
        CHECK(first_ops[0] == 0xFFu && first_ops[1] == 0x66u && first_ops[2] == 0x99u && first_ops[3] == 0x9Fu);
    else
        CHECK(first_ops[0] == 0xFFu && first_ops[1] == 0x9Fu && first_ops[2] == 0x05u && first_ops[3] == 0x66u && first_ops[4] == 0x99u);
    CLEAN();
}

/* A read whose destination is the running firmware (kw/guard.h): no command goes out, no byte arrives. */
static void test_dest(void)
{
    uint32_t cycles;

    ready(fitted());
    memset(nor_array, 0x3C, 4096u);
    memset(b, 0x5A, sizeof b);
    kw_guard_code[0] = (uintptr_t)b + 1000u;
    kw_guard_code[1] = (uintptr_t)b + 2000u;
    cycles = nor_hw.cycles;
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 1001u) == KW_EINVAL && kw_flash_read(&kw_dev_nor0, 0u, b + 1999u, 1u) == KW_EINVAL);
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 4096u) == KW_EINVAL);
    CHECK(kw_flash_sec_read(&kw_dev_nor0, 0u, b + 1990u, 20u) == KW_EINVAL && kw_flash_uid(&kw_dev_nor0, b + 1500u, 16u) == KW_EINVAL);
    CHECK(nor_hw.cycles == cycles && b[0] == 0x5A && b[1000] == 0x5A && b[1999] == 0x5A);
    CHECK(kw_flash_read(&kw_dev_nor0, 0u, b, 1000u) == KW_OK && kw_flash_read(&kw_dev_nor0, 0u, b + 2000u, 100u) == KW_OK);
    CHECK(b[999] == 0x3C && b[1000] == 0x5A && b[1999] == 0x5A && b[2000] == 0x3C);
    kw_guard_code[0] = kw_guard_code[1] = 0u;
    CLEAN();
}

int main(void)
{
    kw_guard_all_open = 1;                      /* boot slots are closed for writing: tests/subsys/storage/test_storage_guard.c */
    test_probe();
    test_absent();
    test_busy_at_probe();
    test_arguments();
#if KW_CFG_SPI_NOR_READ_ONLY
    test_read_only_image();
#else
    test_time();
    test_locks();
    test_erase_time();
    test_orphan();
    test_many_erases();
    test_between();
    test_gate();
    test_power();
    test_fault_sweep();
    test_exchanged();
    test_pieces();
    test_gaps();
#endif
    test_board_part();
    test_order();
    test_dest();
    CHECK(data0()->size == 0x400000u);
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

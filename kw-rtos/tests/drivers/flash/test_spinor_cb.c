/* Host test of kw/spinor.h: the block device behind two functions of the application, on a chip that is busy, absent or
 * dead. What a file system does with it is tested in tests/subsys/fs. The kernel stand-in, one thread. */
#include <stdio.h>
#include <string.h>
#include <kw/kw.h>
#include <kw/spinor.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "nor_chip_model.h"

/* The source is compiled here, so that somebody can wake the sleeping caller (kw_thread_wakeup()). */
static uint32_t woken;                  /* 1: every sleep ends after a small part of a tick */
static int early_sleep(uint32_t ticks)
{
    if (woken == 0u)
        return kw_thread_sleep(ticks);
    kw_sim_time_advance(50);
    return KW_OK;
}
#define kw_thread_sleep early_sleep
#include "../../../drivers/flash/spinor_cb.c"
#undef kw_thread_sleep

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s   [%s]\n", __FILE__, __LINE__, #c, kw_sim_last_violation()); } } while (0)

void kw_busy_wait(uint32_t us) { kw_sim_time_advance(us); }      /* the one kernel call that the stand-in lacks */

static struct nor_chip hw;
static uint8_t array[1 << 18], a[1000], b[1000];
static kw_spinor_t chip;
static uint32_t waits, us_per_byte;

static void select_(void *ctx, int on) { ((struct nor_chip *)ctx)->pins.select(ctx, on, 0u, 10000000u); }
static void xfer(void *ctx, const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    uint32_t i;
    uint8_t v;

    for (i = 0; i < len; i++) {
        v = nor_chip_byte(ctx, tx != NULL ? tx[i] : 0xFFu);
        if (rx != NULL)
            rx[i] = v;
    }
    if (us_per_byte != 0u)
        kw_sim_time_advance(len * us_per_byte);
}
static void at_once(void *ctx) { (void)ctx; waits++; }

static void world(void (*hook)(void *), int thread)
{
    const struct kw_sim_model_cfg cfg = { .param = { nor_chip_find("old-256K") }, .link = { array } };

    kw_sim_bus_reset();
    kw_stub_reset();
    if (thread)
        kw_stub_start();
    nor_chip_init(&hw, &kw_sim_host_env, &cfg);
    memset(&chip, 0, sizeof chip);
    chip.select = select_;
    chip.xfer = xfer;
    chip.wait = hook;
    chip.ctx = &hw;
    waits = us_per_byte = 0;
}

static void test_work(int thread)
{
    uint32_t i;

    world(NULL, thread);
    CHECK(kw_spinor_init(&chip, 0) == KW_OK && chip.size == 262144u && chip.id[1] == 0x40 && chip.dev.block_count == 64u);
    for (i = 0; i < sizeof a; i++)
        a[i] = (uint8_t)(i * 13u);
    CHECK(chip.dev.prog(chip.dev.ctx, 3, 200, a, 700) == 0 && hw.count[0x02] == 4u);
    CHECK(chip.dev.read(chip.dev.ctx, 3, 200, b, 700) == 0 && memcmp(a, b, 700) == 0);
    CHECK(chip.dev.erase(chip.dev.ctx, 3) == 0 && array[3 * 4096 + 300] == 0xFF && hw.count[0x20] == 1u);
    CHECK(kw_sim_time_us() >= 4u * 400u + 45000u && kw_sim_violations == 0u);
    /* Block 4096 loses its high bit in the three address bytes. */
    array[0] = 0x55u;
    CHECK(chip.dev.erase(chip.dev.ctx, 4096u) == KW_EINVAL && array[0] == 0x55u);
    CHECK(chip.dev.prog(chip.dev.ctx, 1u << 20, 0, a, 4) == KW_EINVAL && array[0] == 0x55u);
    CHECK(chip.dev.read(chip.dev.ctx, 63u, 4095u, b, 2) == KW_EINVAL);
    CHECK(chip.dev.read(chip.dev.ctx, 1u, UINT32_MAX, b, 1) == KW_EINVAL);
}

static void test_init(void)
{
    uint64_t t0;

    world(NULL, 1);
    CHECK(kw_spinor_init(NULL, 0) == KW_EINVAL);
    CHECK(kw_spinor_init(&chip, 1u << 25) == KW_EINVAL && kw_spinor_init(&chip, 8192) == KW_EINVAL && kw_spinor_init(&chip, 100001) == KW_EINVAL);
    CHECK(kw_spinor_init(&chip, 1u << 17) == KW_OK && chip.dev.block_count == 32u);
    chip.xfer = NULL;
    CHECK(kw_spinor_init(&chip, 0) == KW_EINVAL);
    world(NULL, 1);
    hw.absent = 1;
#if !KW_CFG_SPI_NOR_SOFT_RESET
    CHECK(kw_spinor_init(&chip, 0) == KW_EIO && kw_sim_time_us() == 0u);
#else
    CHECK(kw_spinor_init(&chip, 0) == KW_EIO && kw_sim_time_us() == NOR_RESET_US);
#endif
    world(NULL, 1);
    hw.busy_until = 30000;                                  /* reset in the middle of an erase */
#if !KW_CFG_SPI_NOR_SOFT_RESET
    CHECK(kw_spinor_init(&chip, 0) == KW_OK && kw_sim_time_us() >= 30000u);
#else
    CHECK(kw_spinor_init(&chip, 0) == KW_OK);               /* the reset ends it */
#endif
    world(NULL, 1);
    hw.dead_busy = 1;
    t0 = kw_sim_time_us();
    CHECK(kw_spinor_init(&chip, 0) == KW_EIO && kw_sim_time_us() - t0 >= 30000000u);
    CHECK(kw_sim_violations == 0u);
}

/* A chip answers nothing for a while after its reset, whatever the pauses of the application are. */
static void test_reset(void)
{
    static void (*const hooks[2])(void *) = { NULL, at_once };
    uint32_t i;

    for (i = 0; i < 4u; i++) {
        world(hooks[i & 1u], i < 2u);
        us_per_byte = 1;
        hw.t_rst = 99;
        CHECK(kw_spinor_init(&chip, 0) == KW_OK && chip.size == 262144u && hw.count[0x99] == KW_CFG_SPI_NOR_SOFT_RESET);
        CHECK(kw_sim_violations == 0u);
    }
}

static void test_wait(void)
{
    uint64_t t0;

    /* With a hook the looks are counted, not the time: a slow erase behind a hook that returns at once does not fail. */
    world(at_once, 1);
    CHECK(kw_spinor_init(&chip, 0) == KW_OK);
    us_per_byte = 1;
    CHECK(chip.dev.erase(chip.dev.ctx, 1) == 0 && waits > 1000u);
    us_per_byte = 0;
    hw.dead_busy = 1;
    hw.no_wel = 0;
    waits = 0;
    CHECK(chip.dev.erase(chip.dev.ctx, 1) < 0);             /* it does not take the write enable */
    CHECK(kw_sim_violations != 0u);                         /* ... which no driver should send to a busy chip */
    world(at_once, 1);
    CHECK(kw_spinor_init(&chip, 0) == KW_OK);
    hw.t_4k = 60000000u;                                    /* time stands still: it never ends */
    CHECK(chip.dev.erase(chip.dev.ctx, 1) == KW_ETIMEOUT && waits == 4000000u);

    /* Without one the driver sleeps, and time counts. */
    world(NULL, 1);
    CHECK(kw_spinor_init(&chip, 0) == KW_OK);
    hw.t_pp = 1000000u;
    t0 = kw_sim_time_us();
    CHECK(chip.dev.prog(chip.dev.ctx, 0, 0, a, 4) == KW_ETIMEOUT && kw_sim_time_us() - t0 >= 100000u && kw_sim_time_us() - t0 < 300000u);
    memset(hw.count, 0, sizeof hw.count);
    CHECK(chip.dev.read(chip.dev.ctx, 1, 0, b, 4) == KW_ETIMEOUT && hw.count[0x03] == 0u && hw.count[0x05] == 1u);
    CHECK(chip.dev.prog(chip.dev.ctx, 1, 0, a, 4) == KW_ETIMEOUT && chip.dev.erase(chip.dev.ctx, 1) == KW_ETIMEOUT);
    kw_sim_time_advance(1000000);
    CHECK(chip.dev.read(chip.dev.ctx, 0, 0, b, 4) == 0 && memcmp(a, b, 4) == 0);
    /* A caller that is woken all the time counts what has passed, not what it asked for: the chip gets its 100 ms. */
    hw.t_pp = 95000u;
    woken = 1;
    CHECK(chip.dev.prog(chip.dev.ctx, 2, 0, a, 4) == 0);
    woken = 0;
    memset(hw.count, 0, sizeof hw.count);
    hw.no_wel = 1;
    CHECK(chip.dev.prog(chip.dev.ctx, 0, 8, a, 4) == KW_EIO && hw.count[0x02] == 0u && chip.dev.erase(chip.dev.ctx, 1) == KW_EIO);
    CHECK(kw_sim_violations == 0u);
}

int main(void)
{
    test_work(1);
    test_work(0);                                           /* before the scheduler starts */
    test_init();
    test_reset();
    test_wait();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

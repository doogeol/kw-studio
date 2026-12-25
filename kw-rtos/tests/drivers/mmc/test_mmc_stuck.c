/* The internal DMA of a controller that does not confirm its stop: the bus side of the controller goes on, block by block, while
 * its registers read 0 or its reset never ends. No buffer goes back to its owner while the controller can still reach it. With a
 * bus clock that can be switched off the controller is switched off for good and every call says so; without one a read ends in
 * kw_fatal_hook(7), and what the controller was given stays mapped.
 *
 * That the controller does not reach a buffer needs no test of its own: the bus reports every access outside a live mapping. */
#include "kw_stub_kernel.h"
#include "mmc_fixture.h"
#include "mmc_shell.h"

#define SPAN        8u                      /* blocks of a transfer: with a fault they take longer than the driver waits */
/* The longest call: KW_CFG_EMMC_RETRIES + 2 attempts, each with a wait of a minute behind it, and one initialisation. */
#define LONGEST_MS  ((KW_CFG_EMMC_RETRIES + 3u) * 70000u)

_Static_assert(KW_CFG_MMC_DMA, "without the internal DMA there is nothing to test");

enum { READ, WRITE, ATTACH };
static const int live_faults[2] = { SHELL_DEAD_LIVE, SHELL_RESET_LIVE };

/* ---- the last resort ---- */
static uint32_t fatals, fatal_live;         /* calls; mappings at that moment */
static int fatal_code;
void kw_fatal_hook(int code, kw_thread_t *thread)
{
    (void)thread;
    fatals++;
    fatal_code = code;
    fatal_live = kw_sim_dma_live();
}

/* ---- one operation with a fault ---- */
static uint32_t odd;                        /* 1: at an odd address, which the DMA does not take */
static int run(int job)
{
    switch (job) {
    case READ:
        return kw_emmc_read(HOST, USER, 100, mmc_back + odd, SPAN);
    case WRITE:
        return kw_emmc_write(HOST, USER, 200, mmc_buf + odd, SPAN);
    default:
        (void)kw_dev_init(1);
        return kw_dev_is_ready(HOST) ? KW_OK : kw_dev_error(HOST);
    }
}

#if MMC_STAND_IN
/* A reset of the whole system: the only end of a stuck controller, and of the mappings that it keeps. */
static void new_system(void)
{
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof *kw_devices[i]->state);
    mmc_hw_new_clocks();
    mmc_hw_power_on();
    mmc_hw_map();
    mmc_shell_set(SHELL_OPEN);
    mmc_forgive();
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
}
#else
static void new_system(void) { mmc_shell_set(SHELL_OPEN); }
#endif

static void prepare(int job)
{
    new_system();
    fatals = fatal_live = 0;
    fatal_code = 0;
    if (job == ATTACH)
        mmc_power_on('A');
    else
        CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_put(USER, 100, SPAN, 5);
    mmc_fill(mmc_buf + odd, SPAN, 6);
}

/* Time for the controller to do what it still can. */
static void later(void)
{
    uint32_t i;

    for (i = 0; i < 12u; i++)
        kw_sim_time_advance(1000000u);
}

/* The fault comes with the first access behind the start of the data phase. */
static int fault_now;
static void in_data(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)addr; (void)width; (void)value; (void)is_write;
    if (mmc_hw_in_data()) {
        kw_sim_watch(NULL, NULL);
        mmc_shell_set(fault_now);
    }
}

static int run_into(int job, int state)
{
    int r;

    fault_now = state;
    kw_sim_watch(in_data, NULL);
    r = run(job);
    kw_sim_watch(NULL, NULL);
    return r;
}

/* ---- the controller confirms, but slowly ---- */
static void test_confirmed(void)
{
    static const uint32_t reads[] = { 0, 1, 2, 3, 9, 50 };
    uint32_t i, blocks;

    for (i = 0; i < sizeof reads / sizeof reads[0]; i++) {
        prepare(READ);
        mmc_shell_slow_reset(reads[i]);
        blocks = mmc_hw_dma_blocks();
        mmc_card.fault.rd_crc_block = 3;
        CHECK(run(READ) == KW_OK && mmc_same(mmc_back, SPAN, 5));       /* the repeat, by DMA, into the same buffer */
        CHECK(mmc_hw_dma_blocks() > blocks + SPAN && H->stuck == 0u && fatals == 0u && mmc_hw_running());
        CHECK(run(WRITE) == KW_OK && mmc_holds(USER, 200, SPAN, 6));
        mmc_shell_slow_reset(0);
        CHECK(kw_sim_dma_live() == mmc_hw_mapped() && mmc_sound());
    }
}

/* ---- it does not ---- */
/* What every call does from then on: it says so, and touches nothing. */
static void check_dead(uint32_t live)
{
    const uint32_t touched = mmc_shell_accesses(), blocks = mmc_hw_dma_blocks();
    uint32_t i, same = 0;
    int gated = mmc_hw_gated();

    memset(mmc_back, 0x5A, sizeof mmc_back);
    if (gated) {
        later();                                                        /* the rest of the data does not come */
        for (i = 0; i < SPAN * 512u; i++)
            same += mmc_back[i] == 0x5Au;
        CHECK(same == SPAN * 512u && mmc_hw_dma_blocks() == blocks && !mmc_hw_running());
    }
    CHECK(run(READ) == KW_EIO && run(WRITE) == KW_EIO);
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 1 && kw_dev_state(HOST) == KW_DEV_FAILED && kw_dev_error(HOST) == KW_EIO);
    CHECK(run(READ) == KW_ENODEV);
    HOST->drv->remove(HOST);
    CHECK(kw_sim_dma_live() == live && (!gated || !mmc_hw_running()) && H->lock.owner == NULL);
    CHECK(HOST->drv->probe(HOST) == KW_EIO);                            /* broken, not absent */
    CHECK(kw_sim_dma_live() == live && (!gated || !mmc_hw_running()));
    CHECK(H->stuck == (gated ? KW_MMC_STUCK_FENCED : KW_MMC_STUCK_LOOSE) && mmc_shell_accesses() == touched);
    CHECK(kw_sim_violations == 0u);
}

static void test_fenced(void)
{
    uint32_t i;
    int job;

    for (i = 0; i < 2u; i++)
        for (job = READ; job <= WRITE; job++) {
            prepare(job);
            CHECK(run_into(job, live_faults[i]) == KW_ENODEV && H->stuck == KW_MMC_STUCK_FENCED && fatals == 0u);
            CHECK(kw_sim_dma_live() == mmc_hw_mapped() && mmc_hw_mapped() == 1u && H->lock.owner == NULL);
            check_dead(0u);
        }
}

/* No clock to switch off: the default of kw_fatal_hook() would have stopped the system. */
static void test_loose(void)
{
    uint32_t i;
    int job;

    for (i = 0; i < 2u; i++)
        for (job = READ; job <= WRITE; job++) {
            prepare(job);
            CHECK(run_into(job, live_faults[i]) == KW_ENODEV && H->stuck == KW_MMC_STUCK_LOOSE && kw_sim_dma_live() == 2u);
            CHECK(fatals == (job == READ) && (job != READ || (fatal_code == 7 && fatal_live == 2u)));
            check_dead(2u);
            later();                        /* it goes on in what it was given */
            CHECK(kw_sim_violations == 0u);
        }
    new_system();
}

/* An interrupt of the controller that comes when its clocks are off, on the interrupt core. */
static void line_level(void *arg) { kw_sim_host_env.irq_set(kw_sim_host_env.host, mmc_host_irq(), *(const int *)arg); }

static void test_late_handler(void)
{
    static int high = 1, low;
    uint32_t i, touched;

    for (i = 0; i < 2u; i++) {
        prepare(READ);
        kw_irq_spurious = 0;
        CHECK(run_into(READ, live_faults[i]) == KW_ENODEV && H->stuck == KW_MMC_STUCK_FENCED);
        touched = mmc_shell_accesses();
        kw_sim_bus_call(line_level, &high);
        CHECK(kw_thread_sleep(5) == KW_OK);
        CHECK(mmc_shell_accesses() == touched && kw_irq_spurious == 1u && kw_sim_violations == 0u);     /* the line is masked */
        kw_sim_bus_call(line_level, &low);
        kw_irq_spurious = 0;
        CHECK(run(READ) == KW_EIO && mmc_shell_accesses() == touched);
        HOST->drv->remove(HOST);
        CHECK(kw_sim_dma_live() == 0u);
    }
}

/* ---- behind every register access ---- */
#if MMC_STAND_IN
/* As in test_mmc_sweep.c: in a row of accesses to one register only each sixteenth. */
#define PLACES 20000u
static uint8_t worth[PLACES];
static uint32_t places, in_row;
static uintptr_t last_addr;

static void look(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width; (void)value; (void)is_write;
    in_row = addr == last_addr ? in_row + 1u : 0u;
    last_addr = addr;
    if (++places < PLACES)
        worth[places] = in_row < 3u || in_row % 16u == 0u;
}

static void fault(void *arg) { mmc_shell_set(*(const int *)arg); }

/* Is the host as a call has to leave it, with the controller still broken? */
static int left_well(int job, int r)
{
    const uint32_t live = kw_sim_dma_live(), touched = mmc_shell_accesses();
    int ok, second;

    if (H->stuck == 0u) {
        ok = fatals == 0u && live == mmc_hw_mapped();                   /* and the bus says whether the DMA had ended */
    } else if (mmc_hw_gated()) {
        ok = H->stuck == KW_MMC_STUCK_FENCED && fatals == 0u && live == mmc_hw_mapped() && !mmc_hw_running() && r != KW_OK;
    } else {
        ok = H->stuck == KW_MMC_STUCK_LOOSE && live == 2u && r != KW_OK && fatals == (job != WRITE) && (job == WRITE || fatal_code == 7);
    }
    later();
    ok = ok && kw_sim_violations == 0u;
    if (H->stuck == 0u || !ok)
        return ok;
    if (job != ATTACH) {
        HOST->drv->remove(HOST);
    } else {
        ok = r == KW_EIO && live == (mmc_hw_gated() ? 0u : 2u);         /* not "not fitted" */
        memset(HOST->state, 0, sizeof *HOST->state);
    }
    second = run(ATTACH);
    return ok && (job != ATTACH || second == KW_EIO) && mmc_shell_accesses() == touched && kw_sim_violations == 0u &&
           kw_sim_dma_live() == (mmc_hw_gated() ? 0u : 2u);
}

/* Returns how many places ended with a stuck controller. */
static uint32_t sweep(int job, int state)
{
    static int how;
    uint64_t start;
    uint32_t n, tried = 0, failed = 0, stuck = 0, bad = 0;

    how = state;
    prepare(job);
    places = 0;
    kw_sim_watch(look, NULL);
    CHECK(run(job) == KW_OK && places > 10u && places < PLACES);
    kw_sim_watch(NULL, NULL);
    for (n = 1; n <= places && bad < 3u; n++) {
        int r, ok;

        if (!worth[n])
            continue;
        tried++;
        prepare(job);
        start = mmc_now_ms();
        kw_sim_at_access(n, fault, &how);
        r = run(job);
        kw_sim_at_access(1u << 30, fault, &how);        /* off, if a repeat was not needed */
        failed += r != KW_OK;
        stuck += H->stuck != 0u;
        ok = r <= KW_OK && mmc_now_ms() - start < LONGEST_MS && H->lock.owner == NULL && mmc_hw_idle();
        ok = left_well(job, r) && ok;
        if (!ok) {
            printf("  job %d, fault %d behind access %u of %u: %d, stuck %u, %u mapped, %u fatal, %s\n", job, state, n, places, r,
                   H->stuck, kw_sim_dma_live(), fatals, kw_sim_last_violation());
            bad++;
        }
    }
    CHECK(bad == 0u && failed >= tried / 2u);
    new_system();
    return stuck;
}

static void sweep_all(int job)
{
    odd = 0;
    CHECK(sweep(job, SHELL_DEAD_LIVE) != 0u);           /* a controller that reads 0 everywhere has confirmed nothing */
    CHECK(sweep(job, SHELL_RESET_LIVE) != 0u);
}

static void test_read(void) { sweep_all(READ); }
static void test_write(void) { sweep_all(WRITE); }
static void test_attach(void) { sweep_all(ATTACH); }

/* Without a buffer that the DMA has there is no such state. */
static void test_by_processor(void)
{
    odd = 1;
    CHECK(sweep(READ, SHELL_DEAD_LIVE) == 0u && sweep(READ, SHELL_RESET_LIVE) == 0u);
    CHECK(sweep(WRITE, SHELL_DEAD_LIVE) == 0u && sweep(WRITE, SHELL_RESET_LIVE) == 0u);
    odd = 0;
}
#endif

/* The next suite, or the end, finds a system that works. */
static void test_end(void)
{
    prepare(READ);
    CHECK(run(READ) == KW_OK && mmc_sound());
}

/* Not a table for the compiler: which cases there are depends on the board. */
void mmc_stuck(void)
{
    static const struct kw_test gated[] = {
        KW_TEST(test_confirmed) KW_TEST(test_fenced) KW_TEST(test_late_handler)
#if MMC_STAND_IN
        KW_TEST(test_read) KW_TEST(test_write) KW_TEST(test_attach) KW_TEST(test_by_processor)
#endif
        KW_TEST(test_end)
    };
    static const struct kw_test always_on[] = {
        KW_TEST(test_confirmed) KW_TEST(test_loose)
#if MMC_STAND_IN
        KW_TEST(test_read) KW_TEST(test_write) KW_TEST(test_attach)
#endif
        KW_TEST(test_end)
    };

    if (mmc_hw_gated())
        mmc_run(gated, sizeof gated / sizeof gated[0]);
    else
        mmc_run(always_on, sizeof always_on / sizeof always_on[0]);
}

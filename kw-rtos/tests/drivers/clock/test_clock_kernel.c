/* Host test of class clock and driver clk_reg on the REAL kernel: the cases of clock_cases.c, and threads on several cores
 * that switch clocks with common parents and common registers. */
#include "clock_cases.h"
#include "kw_test_pool.h"

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware */

void platform_reset(void)                       /* the bus stays: the simulated cores use it */
{
    kw_sim_at_access(1, NULL, NULL);
}
void platform_start(void) { }

#define ROUNDS 10000u

static uint32_t errors, stop, rate_rounds;

/* Threads 0 and 1: clocks 6 and 8, both behind clock 3. The gate of clock 8 lies in the register of the divider of 3. */
static void switcher(void *arg)
{
    uint32_t id = arg == NULL ? 6u : 8u, off = id == 6u ? GATES : SPI_MUX_DIV, i, wrong = 0;

    for (i = 0; i < ROUNDS; i++) {
        wrong += kw_clkdev_enable(&kw_dev_clk0, id) != KW_OK;
        wrong += !clk_reg_model_bit(&m0, off, id) || !clk_reg_model_bit(&m0, GATES, 3);
        wrong += kw_clkdev_disable(&kw_dev_clk0, id) != KW_OK;
        wrong += clk_reg_model_bit(&m0, off, id);
        if ((i & 63u) == 63u)
            kw_thread_yield();                  /* on one core the others get their turn, too */
    }
    (void)__atomic_add_fetch(&errors, wrong, __ATOMIC_SEQ_CST);
    (void)kw_sem_give(&done);
}

/* Thread 2: the divider of clock 3. */
static void rate_changer(void *arg)
{
    uint32_t i, wrong = 0;

    (void)arg;
    for (i = 0; !__atomic_load_n(&stop, __ATOMIC_SEQ_CST); i++) {
        wrong += kw_clkdev_set_rate(&kw_dev_clk0, 3, 24000000u >> (i & 7u)) != KW_OK;
        wrong += kw_clkdev_get_rate(&kw_dev_clk0, 3) != 24000000u >> (i & 7u);
        if ((i & 63u) == 63u)
            kw_thread_yield();
    }
    rate_rounds = i;
    (void)__atomic_add_fetch(&errors, wrong, __ATOMIC_SEQ_CST);
    (void)kw_sem_give(&done);
}

static void test_threads(void)
{
    CHECK(world_reset(0) == 0);
    clk_reg_model_set(&m0, GATES_LOW, KW_BIT(2));
    errors = stop = 0;
    spawn("rate", rate_changer, NULL, 12, KW_CORE(NCORES > 2 ? 2 : NCORES - 1));
    spawn("sw6", switcher, NULL, 12, KW_CORE(0));
    spawn("sw8", switcher, &errors, 12, KW_CORE(NCORES > 1 ? 1 : 0));
    wait_done(2);
    __atomic_store_n(&stop, 1u, __ATOMIC_SEQ_CST);
    wait_done(1);
    CHECK(errors == 0u && rate_rounds > 0u);
    CHECK(COUNT(&kw_dev_clk0, 6) == 0u && COUNT(&kw_dev_clk0, 8) == 0u && COUNT(&kw_dev_clk0, 3) == 0u);
    CHECK(COUNT(&kw_dev_clk0, 0) == 1u && clk_reg_model_get(&m0, GATES) == 0u && !clk_reg_model_bit(&m0, SPI_MUX_DIV, 8));
    CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
}

KW_TESTS_BEGIN
    CLOCK_CASES
    KW_TEST(test_threads)
KW_TESTS_END

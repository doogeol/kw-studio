/* Host test of class spmi on the REAL kernel, with one and with several simulated cores: the common cases, where threads
 * sleep and interrupts wake them, and what needs several threads. Time of the hardware moves with the ticks. */
#include "spmi_world.h"
#include <kw/dtcfg/xspmi.h>

/* Shared between threads. */
static int  get(const int *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
static void set(int *p, int v) { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }
static int  add(int *p) { return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }
static int wrong;

/* The module loader: every caller of this test is firmware. */
const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }

void kw_test_boot(void)
{
    kw_sim_bus_reset();
    world_power_on();
}

/* ---- a bus that is not there yet --------------------------------------------------------------------------- */
/* Its data is zeroed memory without a mutex: two threads that met there would make the kernel follow a NULL list. */
static void knock(void *arg)
{
    uint8_t b = 0;
    int i;

    (void)arg;
    for (i = 0; i < 1000; i++)
        if (kw_spmi_write(BUS, 3, 0, &b, 1) != KW_ENODEV || kw_spmi_update(BUS, 3, 0, 1, 1) != KW_ENODEV)
            (void)add(&wrong);
    (void)kw_sem_give(&done);
}

static void test_never_bound(void)
{
    CHECK(kw_dev_init(1) == 0 && !kw_dev_is_ready(BUS));
    spawn("knock0", knock, NULL, 10, KW_CORE(0));
    spawn("knock1", knock, NULL, 10, KW_CORE(NCORES - 1));
    wait_done(2);
    CHECK(get(&wrong) == 0);
}

static void test_cases(void)
{
    CHECK(kw_spmi_driver_register(&kw_drv_xspmi, KW_DT_COMPAT_XSPMI) == KW_OK && kw_dev_is_ready(BUS));
    CHECK((BUS->state->flags & KW_DEV_F_IRQ) != 0u);
    spmi_cases();
}

/* A thread that has asked for the lock before the driver went still has it when the next one is probed. */
static void test_replaced_driver(void)
{
    uint8_t v;

    CHECK(kw_driver_unregister(&kw_drv_xspmi) == KW_OK && kw_spmi_bus_lock(BUS) == KW_OK);
    CHECK(kw_spmi_driver_register(&kw_drv_xspmi, KW_DT_COMPAT_XSPMI) == KW_OK && spmi0_data()->bus.lock.nest == 1u);
    kw_spmi_bus_unlock(BUS);
    CHECK(kw_spmi_read(BUS, 3, 0, &v, 1) == KW_OK && spmi0_data()->bus.lock.owner == NULL);
}

/* ---- several threads ---------------------------------------------------------------------------------------------- */
/* Each thread flips its own bit of one register: an update that is torn apart loses the bit of the other one. */
static void flipper(void *arg)
{
    uint8_t bit = (uint8_t)(1u << (uintptr_t)arg);
    int i;

    for (i = 1; i <= 2000; i++) {
        if (((spmi_slave_reg(s3, 0xA0) & bit) != 0u) == (i & 1))            /* not as this thread has left it */
            (void)add(&wrong);
        if (kw_spmi_update(BUS, 3, 0xA0, bit, (i & 1) ? bit : 0u) != KW_OK || ((spmi_slave_reg(s3, 0xA0) & bit) != 0u) != (i & 1))
            (void)add(&wrong);
    }
    (void)kw_sem_give(&done);
}

static void test_updates(void)
{
    spawn("flipper0", flipper, (void *)0, 10, KW_CORE(0));
    spawn("flipper7", flipper, (void *)7, 10, KW_CORE(NCORES - 1));
    wait_done(2);
    CHECK(get(&wrong) == 0 && spmi_slave_reg(s3, 0xA0) == 0u && spmi0_data()->bus.lock.owner == NULL);
}

/* ---- the driver goes and comes, the system sleeps and wakes, and threads use the bus ----------------------------------- */
static int stop_load, moved;
static void load(void *arg)
{
    uint8_t v;
    int r;

    (void)arg;
    while (!get(&stop_load)) {
        v = 0;
        r = kw_spmi_read(BUS, 3, 0xB0, &v, 1);
        if (r == KW_OK && v == 0x3D)
            (void)add(&moved);
        else if (r == KW_ENODEV)
            (void)kw_thread_sleep(1);       /* a refused call reaches no point at which this port switches threads */
        else
            (void)add(&wrong);
    }
    (void)kw_sem_give(&done);
}

static void test_under_load(void)
{
    int i;

    spmi_slave_define(s3, 0xB0, 0x3D, 0);
    spawn("load0", load, NULL, 12, KW_CORE(0));
    spawn("load1", load, NULL, 12, KW_CORE(NCORES - 1));
    for (i = 0; i < 40; i++) {
        (void)kw_thread_sleep(3);
        if (i % 2 == 0) {
            CHECK(kw_pm_suspend() == KW_OK && simclk_on[1] == 0);
            (void)kw_thread_sleep(2);
            CHECK(kw_pm_resume() == 0);
        } else {
            CHECK(kw_driver_unregister(&kw_drv_xspmi) == KW_OK && simclk_on[1] == 0);
            (void)kw_thread_sleep(2);
            CHECK(kw_spmi_driver_register(&kw_drv_xspmi, KW_DT_COMPAT_XSPMI) == KW_OK);
        }
    }
    set(&stop_load, 1);
    wait_done(2);
    CHECK(get(&wrong) == 0 && get(&moved) > 0 && clockless == 0u);
}

static void test_nothing_left(void)
{
    if (kw_sim_violations != 0u || kw_drv_irq_missed != 0u || kw_irq_spurious != 0u)
        printf("missed %u, spurious %u; violation: %s\n", (unsigned)kw_drv_irq_missed, (unsigned)kw_irq_spurious,
               kw_sim_last_violation());
    CHECK(kw_sim_violations == 0u && kw_irq_spurious == 0u && kw_drv_irq_missed == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_never_bound)
    KW_TEST(test_cases)
    KW_TEST(test_replaced_driver)
    KW_TEST(test_updates)
    KW_TEST(test_under_load)
    KW_TEST(test_nothing_left)
KW_TESTS_END

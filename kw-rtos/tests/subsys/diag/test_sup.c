/* Supervision, with the real driver of the watchdog on its model. The test calls the function of the timer itself, so that
 * every run of it is counted; test_timer lets the kernel do it. */
#include <setjmp.h>
#include "kw_test_pool.h"
#include "../../drivers/watchdog/wdt_test.h"
#ifndef KW_TEST_SUP_SOURCE                /* the negative control brings one with a defect */
#define KW_TEST_SUP_SOURCE "../../../subsys/diag/kw_sup.c"
#endif
#include KW_TEST_SUP_SOURCE

/* ---- stand-ins ------------------------------------------------------------------------------------------- */
static struct { uint32_t cause, code, aux0; const char *name; uint32_t feeds; } record;
static uint32_t captures, acts, level_now;
static jmp_buf after_act;

void kw_crash_capture_fault(const kw_fault_info_t *info) { (void)info; }
void kw_crash_capture(uint32_t cause, uint32_t code, const kw_thread_t *thread, const char *name, uint32_t aux0, uint32_t aux1)
{
    CHECK(thread == NULL && aux1 == 0);
    captures++;
    record.cause = cause;
    record.code = code;
    record.name = name;
    record.aux0 = aux0;
}
uint32_t kw_recovery_level(void) { return level_now; }
void kw_recovery_act(uint32_t cause)
{
    CHECK(cause == KW_CRASH_SUPERVISION && captures == 1);
    acts++;
    longjmp(after_act, 1);
}
const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }

/* ---- helpers --------------------------------------------------------------------------------------------- */
/* A start of the chip. Without a watchdog no device is touched. */
static int stoppable = 1;
static void world(uint32_t boot_ms)
{
    if (sup.period_ms != 0u)
        (void)kw_timer_stop(&sup.timer);
    memset(clients, 0, sizeof(clients));
    memset(&sup, 0, sizeof(sup));
    memset(&record, 0, sizeof(record));
    captures = acts = level_now = 0;
    trial = 0;
    memset(&boot_info, 0, sizeof(boot_info));
    kw_sim_bus_reset();
    chip_reset(stoppable, boot_ms);
    devices_reset();
    CHECK(kw_dev_init(0) == 0 && kw_dev_is_ready(WDT));
}

static int begin(const struct kw_device *wdt, uint32_t period_ms)
{
    int r = kw_sup_start(wdt, period_ms);

    if (r == KW_OK)
        (void)kw_timer_stop(&sup.timer);
    return r;
}

/* One run of the timer. Returns 1 when it has reported a client. */
static int run_once(void)
{
    if (setjmp(after_act) != 0)
        return 1;
    tick(NULL);
    return 0;
}

static uint32_t runs_until_late(uint32_t limit)
{
    uint32_t n = 1;

    while (n <= limit && !run_once())
        n++;
    return n;
}

/* ---- tests ------------------------------------------------------------------------------------------------ */
static void test_arguments(void)
{
    world(0);
    CHECK(kw_sup_register("early", 100) == KW_EINVAL);
    CHECK(kw_sup_start(NULL, 0) == KW_EINVAL && kw_sup_start(NULL, 60001) == KW_EINVAL);
    CHECK(begin(NULL, 60000) == KW_OK && kw_sup_start(NULL, 100) == KW_EBUSY);
    world(0);
    CHECK(begin(NULL, 100) == KW_OK);
    CHECK(kw_sup_register(NULL, 100) == KW_EINVAL && kw_sup_register("x", 0) == KW_EINVAL && kw_sup_register("x", 25501) == KW_EINVAL);
    CHECK(kw_sup_register("x", 0xFFFFFFFFu) == KW_EINVAL && kw_sup_register("longest", 25500) == 0);
    CHECK(kw_sup_register("b", 1) == 1 && kw_sup_register("c", 1) == 2 && kw_sup_register("d", 1) == 3);
    CHECK(kw_sup_register("e", 1) == KW_ENOSPC);
    CHECK(kw_sup_unregister(-1) == KW_EINVAL && kw_sup_unregister(KW_CFG_SUP_CLIENTS) == KW_EINVAL && kw_sup_unregister(1) == KW_OK);
    CHECK(kw_sup_unregister(1) == KW_EINVAL && kw_sup_register("e", 1) == 1);
}

/* Never earlier than the time-out after the registration, although the next run may come at once, and one run later at most. */
static void test_first_checkin(void)
{
    uint32_t periods;

    for (periods = 1; periods <= 3; periods++) {
        world(0);
        CHECK(begin(NULL, 100) == KW_OK && kw_sup_register("client", 100u * periods - (periods == 2 ? 99u : 0u)) == 0);
        CHECK(runs_until_late(10) == periods + 1u && captures == 1 && acts == 1);
        CHECK(record.cause == KW_CRASH_SUPERVISION && record.code == 0 && strcmp(record.name, "client") == 0);
        CHECK(record.aux0 == (uint32_t)(uintptr_t)record.name);
        CHECK(runs_until_late(10) == 11 && captures == 1);              /* once */
    }
}

static void test_checkins(void)
{
    uint32_t i;
    int a, b;

    world(0);
    CHECK(begin(NULL, 10) == KW_OK);
    a = kw_sup_register("first", 30);
    b = kw_sup_register("second", 50);
    CHECK(a == 0 && b == 1);
    for (i = 0; i < 60; i++) {
        if (i % 3u == 0u)                       /* on time: every 3 periods */
            kw_sup_checkin(a);
        kw_sup_checkin(b);                      /* early, and more than once in a period */
        kw_sup_checkin(b);
        CHECK(run_once() == 0);
    }
    kw_sup_checkin(a);
    kw_sup_checkin(b);
    for (i = 0; i < 5; i++) {                   /* the second one is a period late */
        CHECK(run_once() == 0);
        kw_sup_checkin(a);
    }
    CHECK(run_once() == 1 && record.code == 1 && strcmp(record.name, "second") == 0);
}

static void test_unregister(void)
{
    struct client before[KW_CFG_SUP_CLIENTS];
    int a, b;

    world(0);
    CHECK(begin(NULL, 10) == KW_OK);
    CHECK(runs_until_late(5) == 6);             /* without a client nobody is late */
    a = kw_sup_register("goes", 10);
    b = kw_sup_register("stays", 40);
    CHECK(run_once() == 0 && kw_sup_unregister(a) == KW_OK && run_once() == 0 && run_once() == 0);
    memcpy(before, clients, sizeof(before));
    kw_sup_checkin(KW_ENOSPC);                  /* an error code that nobody looked at */
    kw_sup_checkin(KW_CFG_SUP_CLIENTS);
    CHECK(memcmp(before, clients, sizeof(before)) == 0);
    kw_sup_checkin(a);                          /* an id that is dead brings nobody back */
    CHECK(runs_until_late(10) == 2 && record.code == (uint32_t)b);
}

static void test_purge(void)
{
    static const char module[] = "one\0two";
    uintptr_t lo = (uintptr_t)module;

    world(0);
    CHECK(begin(NULL, 10) == KW_OK && kw_sup_register(module, 10) == 0 && kw_sup_register("firmware", 1000) == 1);
    CHECK(kw_sup_register(module + 4, 10) == 2);
    CHECK(kw_sup_purge_range(lo + 5u, lo + 8u) == 0 && kw_sup_purge_range(lo, lo + 4u) == 1 && kw_sup_purge_range(lo, lo + 5u) == 1);
    CHECK(kw_sup_purge_range(lo, lo + 8u) == 0 && clients[1].name != NULL && runs_until_late(5) == 6);
}

static void test_status(void)
{
    uint32_t period = 9, left = 9;

    world(0);
    CHECK(begin(NULL, 10) == KW_OK && kw_sup_register("pump", 40) == 0);
    CHECK(run_once() == 0 && run_once() == 0);
    CHECK(strcmp(kw_diag_sup_client(0, &period, &left), "pump") == 0 && period == 4 && left == 3);
    CHECK(kw_diag_sup_client(1, &period, &left) == NULL);
}

static void test_watchdog(void)
{
    uint32_t i;

    world(0);
    CHECK(kw_wdt_get_timeout(WDT) == 5000);
    CHECK(begin(WDT, 1667) == KW_EINVAL && hw.feeds == 0 && kw_wdt_status(WDT) == 0 && sup.period_ms == 0);
    CHECK(begin(WDT, 1666) == KW_OK && kw_wdt_status(WDT) == KW_WDT_ST_RUNNING && kw_sup_register("client", 1666) == 0);
    for (i = 0; i < 10; i++) {
        kw_sim_time_advance(1666000);
        kw_sup_checkin(0);
        CHECK(run_once() == 0 && kw_wdt_time_left(WDT) == 5000);
    }
    /* The client stops: nobody feeds from the moment it is late, and the hardware resets. */
    kw_sim_time_advance(1666000);
    CHECK(run_once() == 1 && kw_wdt_time_left(WDT) == 3334);
    kw_sup_checkin(0);
    kw_sim_time_advance(1666000);
    CHECK(run_once() == 0 && kw_wdt_time_left(WDT) == 1668 && hw.expired == 0);
    kw_sim_time_advance(1668000);
    CHECK(hw.expired == 1);
}

static void test_trial(void)
{
    uint64_t before;

    boot_info.version = 1;
    world(10000);
    trial = 1;
    boot_info.version = 1;
    boot_info.flags = KW_BOOT_F_WDT;
    before = kw_sim_access_count();
    CHECK(begin(WDT, 1000) == KW_EPERM && kw_sim_access_count() == before && sup.period_ms == 0);
    CHECK(begin(NULL, 1000) == KW_OK);                  /* without the watchdog it may */
    trial = 0;                                          /* kw_update_confirm() */
    (void)kw_timer_stop(&sup.timer);
    memset(&sup, 0, sizeof(sup));
    CHECK(begin(WDT, 1000) == KW_OK && kw_wdt_time_left(WDT) == 5000);
}

/* A failure is to halt with its record in RAM; a watchdog that nobody could stop would end that. */
static void test_last_level(void)
{
    world(0);
    level_now = KW_RECOVERY_LAST;
    CHECK(begin(WDT, 1000) == KW_OK && kw_wdt_status(WDT) == 0 && kw_sup_register("client", 1000) == 0);
    CHECK(run_once() == 0 && hw.feeds == 0 && run_once() == 1 && record.code == 0);
}

/* A loader has started the watchdog: a run at the last level must not end just because nobody feeds it. One that cannot be
 * stopped is fed until a client is late. */
static void test_last_level_running(void)
{
    uint32_t i;

    for (stoppable = 1; stoppable >= 0; stoppable--) {
        world(3000);
        level_now = KW_RECOVERY_LAST;
        CHECK(kw_wdt_status(WDT) == KW_WDT_ST_RUNNING && begin(WDT, 1000) == KW_OK && kw_sup_register("client", 1000) == 0);
        for (i = 0; i < 10; i++) {
            kw_sim_time_advance(1000000);
            kw_sup_checkin(0);
            CHECK(run_once() == 0);
        }
        CHECK(hw.expired == 0 && kw_wdt_status(WDT) == (stoppable ? 0u : KW_WDT_ST_RUNNING));
        CHECK(run_once() == 1 && record.code == 0);
    }
    stoppable = 1;
    kw_sim_violations = 0;                              /* the model reports the attempt to stop what cannot be stopped */
}

static void test_start_fails(void)
{
    world(0);
    kw_dev_wdt0.state->state = KW_DEV_FAILED;           /* as a probe that failed leaves it */
    CHECK(begin(WDT, 1000) < 0 && sup.period_ms == 0 && begin(NULL, 1000) == KW_OK);
}

/* Two threads that register at the same moment get two entries. */
static volatile uint32_t go, here, ids[2];
static void registers(void *arg)
{
    uint32_t me = (uint32_t)(uintptr_t)arg, round;

    for (round = 1; round <= 1000; round++) {
        (void)__atomic_add_fetch(&here, 1, __ATOMIC_ACQ_REL);
        while (__atomic_load_n(&go, __ATOMIC_ACQUIRE) < round)
            kw_thread_yield();
        ids[me] = (uint32_t)kw_sup_register(me ? "b" : "a", 10);
    }
    kw_sem_give(&done);
}

static void test_two_registrations(void)
{
    uint32_t round, bad = 0;

    world(0);
    CHECK(begin(NULL, 10) == KW_OK);
    go = here = 0;
    (void)spawn("a", registers, (void *)0, 10, KW_AFFINITY_ANY);
    (void)spawn("b", registers, (void *)1, 10, KW_AFFINITY_ANY);
    for (round = 1; round <= 1000; round++) {
        while (__atomic_load_n(&here, __ATOMIC_ACQUIRE) < 2u * round)
            kw_thread_sleep(1);
        if (round > 1)
            bad += ids[0] == ids[1] || ids[0] > 1u || ids[1] > 1u || clients[ids[0]].name[0] != 'a' || clients[ids[1]].name[0] != 'b';
        CHECK(round == 1 || (kw_sup_unregister(0) == KW_OK && kw_sup_unregister(1) == KW_OK));
        __atomic_store_n(&go, round, __ATOMIC_RELEASE);
    }
    CHECK(bad == 0);
    wait_done(2);
}

static void test_timer(void)
{
    uint32_t i, fed;

    world(0);
    CHECK(kw_sup_start(WDT, 20) == KW_OK && kw_sup_register("runner", 2000) == 0);
    fed = hw.feeds;
    for (i = 0; i < 10; i++) {
        kw_thread_sleep(20);
        kw_sup_checkin(0);
    }
    CHECK(hw.feeds >= fed + 5u && captures == 0);
    world(0);
}

KW_TESTS_BEGIN
    KW_TEST(test_arguments)
    KW_TEST(test_first_checkin)
    KW_TEST(test_checkins)
    KW_TEST(test_unregister)
    KW_TEST(test_purge)
    KW_TEST(test_status)
    KW_TEST(test_watchdog)
    KW_TEST(test_trial)
    KW_TEST(test_last_level)
    KW_TEST(test_last_level_running)
    KW_TEST(test_start_fails)
    KW_TEST(test_two_registrations)
    KW_TEST(test_timer)
KW_TESTS_END

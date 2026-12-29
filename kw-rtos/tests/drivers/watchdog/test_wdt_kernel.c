/* Host test of the feeder of class watchdog on the REAL kernel. The time-outs are a tenth of those of a product, because a
 * tick lasts some time on the host. NO_FEEDER: the firmware forgets to start the feeder before its long initialisation.
 * 실제 커널에서 watchdog 클래스의 갱신 스레드를 호스트로 테스트한다. 호스트에서는 한 틱에 시간이 제법 걸려 타임아웃을 제품의
 * 10분의 1로 줄인다. NO_FEEDER에서는 펌웨어가 긴 초기화 전에 갱신 스레드 시작을 빠뜨린다. */
#include <string.h>
#include "kw_test_pool.h"
#include "wdt_test.h"

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

static uint32_t stack[512];

/* The main() of a firmware whose loader has started the watchdog with 200 ms.
 * 로더가 200 ms로 watchdog을 시작한 펌웨어의 main() */
void kw_test_boot(void)
{
    kw_sim_bus_reset();
    chip_reset(1, 200);
    help_sleep = 1000;                          /* a flash that ends an erase first / 먼저 지우기를 끝내는 플래시 */
    CHECK(kw_wdt_service_start(WDT, 50, stack, sizeof stack, 8) == KW_ENODEV);
    CHECK(kw_dev_init(0) == 0 && kw_wdt_set_timeout(WDT, 200) == KW_OK);
#ifndef NO_FEEDER
    CHECK(kw_wdt_service_start(WDT, 50, stack, sizeof stack, 8) == KW_OK);
#endif
}

static void test_long_init(void)
{
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(&kw_dev_help0));
#ifdef NO_FEEDER
    CHECK(hw.expired == 1u);
    CHECK(kw_wdt_service_stop() == KW_EINVAL && kw_wdt_set_timeout(WDT, 500) == KW_OK);
    CHECK(kw_wdt_service_start(WDT, 50, stack, sizeof stack, 8) == KW_OK && kw_thread_sleep(1000) == KW_OK);
    CHECK(hw.expired == 1u && kw_wdt_status(WDT) == (KW_WDT_ST_RUNNING | KW_WDT_ST_RESET_CAUSE));
#else
    CHECK(hw.expired == 0u && hw.feeds >= 15u);
    CHECK(kw_wdt_service_start(WDT, 50, stack, sizeof stack, 8) == KW_EBUSY);
#endif
    CHECK(kw_wdt_service_stop() == KW_OK);
}

static void test_arguments(void)
{
    CHECK(kw_wdt_service_stop() == KW_EINVAL);
    CHECK(kw_wdt_service_start(NULL, 50, stack, sizeof stack, 8) == KW_EINVAL);
    CHECK(kw_wdt_service_start(WDT, 0, stack, sizeof stack, 8) == KW_EINVAL);
    CHECK(kw_wdt_service_start(WDT, 0xFFFFFFFFu, stack, sizeof stack, 8) == KW_EINVAL);
    CHECK(kw_wdt_service_start(WDT, 0x7FFFFFFFu / KW_CFG_TICK_HZ + 1u, stack, sizeof stack, 8) == KW_EINVAL);
    CHECK(kw_wdt_service_start(WDT, 50, stack, 8, 8) == KW_EINVAL);         /* the thread is refused: nothing is left behind
         * 스레드 요청이 거부돼도 아무것도 남지 않는다. */
    trial = 1;
    boot_info.version = 1;
    boot_info.flags = KW_BOOT_F_WDT;
    CHECK(kw_wdt_service_start(WDT, 50, stack, sizeof stack, 8) == KW_EPERM);
    trial = 0;
    boot_info.version = 0;
}

static uint32_t spin_ticks;
static void spinner(void *arg)
{
    kw_tick_t end = kw_tick_get() + spin_ticks;

    (void)arg;
    while (kw_tick_get() < end)
        ;
    (void)kw_sem_give(&done);
}

/* The feeder has the lowest priority: it shows that threads of that priority still run.
 * 갱신 스레드는 우선순위가 가장 낮다. 이 우선순위의 스레드도 여전히 실행되는지 보여 준다. */
static void test_service(void)
{
    uint32_t i, n = hw.expired, feeds;

    CHECK(kw_wdt_set_timeout(WDT, 504) == KW_OK);
    CHECK(kw_wdt_service_start(WDT, 100, stack, sizeof stack, KW_CFG_PRIO_LEVELS - 2u) == KW_OK);
    CHECK(kw_thread_sleep(3000) == KW_OK && hw.expired == n);
    spin_ticks = 700;
    for (i = 0; i < NCORES; i++)
        spawn("spin", spinner, NULL, 12, KW_CORE(i));
    wait_done(NCORES);
    CHECK(hw.expired == n + 1u);
    for (i = 0; i < 20u; i++) {
        CHECK(kw_wdt_service_stop() == KW_OK);
        memset(stack, 0xEE, sizeof stack);      /* the thread has ended: its stack is free at once
                                                 * 스레드가 끝나면 스택이 즉시 해제된다. */
        feeds = hw.feeds;
        CHECK(kw_thread_sleep(i % 3u) == KW_OK && hw.feeds == feeds);
        CHECK(kw_wdt_service_start(WDT, 1, stack, sizeof stack, 9) == KW_OK);
    }
    CHECK(kw_wdt_service_stop() == KW_OK && kw_wdt_stop(WDT) == KW_OK);
}

/* A caller that may not block: the feeder ends, but its stack is not free before a second call.
 * 대기할 수 없는 호출자다. 갱신 스레드는 끝나지만 두 번째 호출 전에는 스택이 해제되지 않는다. */
static void test_stop_masked(void)
{
    uint32_t key;

    CHECK(kw_wdt_service_start(WDT, 100, stack, sizeof stack, 8) == KW_OK && kw_thread_sleep(10) == KW_OK);
    key = kw_irq_lock();
    CHECK(kw_wdt_service_stop() == KW_EISR);
    kw_irq_unlock(key);
    CHECK(kw_wdt_service_start(WDT, 100, stack, sizeof stack, 8) == KW_EBUSY);
    CHECK(kw_wdt_service_stop() == KW_OK && kw_wdt_service_stop() == KW_EINVAL && kw_wdt_stop(WDT) == KW_OK);
}

/* A watchdog whose feed calls the function that waits for the end of the feeder: refused, and the feeder goes on.
 * watchdog 갱신 중에 갱신 스레드의 종료를 기다리는 함수를 호출한다. 호출은 거부되고 갱신 스레드는 계속 실행된다. */
static uint32_t own_feeds, own_errors;
static int own_start(const struct kw_device *dev) { (void)dev; return KW_OK; }
static int own_feed(const struct kw_device *dev)
{
    (void)dev;
    if (__atomic_load_n(&own_feeds, __ATOMIC_SEQ_CST) == 0u && kw_wdt_service_stop() != KW_EINVAL)
        (void)__atomic_add_fetch(&own_errors, 1u, __ATOMIC_SEQ_CST);
    (void)__atomic_add_fetch(&own_feeds, 1u, __ATOMIC_SEQ_CST);
    return KW_OK;
}
static const struct kw_watchdog_ops own_api = { .start = own_start, .feed = own_feed };
static struct kw_devstate own_state = { .state = KW_DEV_READY };
static const struct kw_device kw_test_watchdog_dev = { .api = &own_api, .state = &own_state };
const struct kw_device *const kw_test_extra_device = &kw_test_watchdog_dev;

static void test_stop_from_the_feeder(void)
{
    CHECK(kw_wdt_service_start(&kw_test_watchdog_dev, 5, stack, sizeof stack, 8) == KW_OK && kw_thread_sleep(200) == KW_OK);
    CHECK(__atomic_load_n(&own_feeds, __ATOMIC_SEQ_CST) > 5u && __atomic_load_n(&own_errors, __ATOMIC_SEQ_CST) == 0u);
    CHECK(kw_wdt_service_stop() == KW_OK);
}

/* The shortest period is one tick, also when a tick is longer than a millisecond.
 * 한 틱이 1밀리초보다 길어도 최소 주기는 한 틱이다. */
static void test_shortest_period(void)
{
    uint32_t feeds;

    CHECK(kw_wdt_service_start(WDT, 1, stack, sizeof stack, KW_CFG_PRIO_LEVELS - 2u) == KW_OK && kw_thread_sleep(5) == KW_OK);
    feeds = hw.feeds;
    CHECK(kw_thread_sleep(20) == KW_OK);
    CHECK(hw.feeds != feeds && hw.feeds - feeds <= 25u);
    CHECK(kw_wdt_service_stop() == KW_OK && kw_wdt_stop(WDT) == KW_OK);
}

static void test_suspend(void)
{
    uint32_t i, n = hw.expired;

    CHECK(kw_wdt_set_timeout(WDT, 400) == KW_OK);
    CHECK(kw_wdt_service_start(WDT, 100, stack, sizeof stack, 8) == KW_OK && kw_thread_sleep(10) == KW_OK);
    for (i = 0; i < 2u; i++) {
        CHECK(kw_pm_suspend() == KW_OK && (REG(XWDT_CTRL) & XWDT_CTRL_EN) == 0u && COUNT_OF_CLOCK == 0u);
        CHECK(kw_thread_sleep(1000) == KW_OK);                  /* the feeder goes on and is refused
                                                                 * 갱신 스레드가 계속 실행되지만 요청은 거부된다. */
        CHECK(kw_pm_resume() == 0 && kw_wdt_status(WDT) % 2u == KW_WDT_ST_RUNNING && kw_wdt_get_timeout(WDT) == 400u);
        CHECK(COUNT_OF_CLOCK == 1u && kw_thread_sleep(3000) == KW_OK);
    }
    CHECK(hw.expired == n && kw_wdt_service_stop() == KW_OK && kw_wdt_stop(WDT) == KW_OK);
    /* Suspended before the feeder has run for the first time: it starts the watchdog once the device is back.
     * 갱신 스레드가 처음 실행되기 전에 일시 중단한다. 장치가 복귀하면 갱신 스레드가 watchdog을 시작한다. */
    CHECK(kw_wdt_service_start(WDT, 100, stack, sizeof stack, KW_CFG_PRIO_LEVELS - 2u) == KW_OK && kw_pm_suspend() == KW_OK);
    CHECK(kw_thread_sleep(500) == KW_OK && (REG(XWDT_CTRL) & XWDT_CTRL_EN) == 0u);
    CHECK(kw_pm_resume() == 0 && kw_thread_sleep(300) == KW_OK && kw_wdt_status(WDT) % 2u == KW_WDT_ST_RUNNING);
    CHECK(kw_thread_sleep(1000) == KW_OK && hw.expired == n && kw_wdt_service_stop() == KW_OK && kw_wdt_stop(WDT) == KW_OK);
    CHECK(kw_sim_violations == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_long_init)
    KW_TEST(test_arguments)
    KW_TEST(test_service)
    KW_TEST(test_stop_masked)
    KW_TEST(test_stop_from_the_feeder)
    KW_TEST(test_shortest_period)
    KW_TEST(test_suspend)
KW_TESTS_END

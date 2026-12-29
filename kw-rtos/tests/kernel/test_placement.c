/* Real defaults, including boot with missing CPUs and explicit reassignment.
 * 부팅 시 코어 누락과 명시적인 재배치를 포함해 실제 기본 설정을 확인한다. */
#include "kw_test.h"
#include "kw_internal.h"

static kw_thread_t threads[NCORES + 1];
static uint32_t stacks[NCORES + 1][256], phase;

static void boot_worker(void *arg)
{
    (void)arg;
    CHECK(kw_core_id() == 0);
}

void kw_test_boot(void)
{
    uint32_t i, used = 0;
    for (i = 0; i < NCORES; i++) {
        CHECK(kw_thread_create(&threads[i], "boot", boot_worker, NULL, stacks[i],
                               sizeof stacks[i], 15, KW_AFFINITY_ANY) == KW_OK);
        used |= kw_thread_get_affinity(&threads[i]);
    }
    CHECK(used == KW_CORE_MASK_ALL);
#if KW_CFG_TICK_HZ >= 500
    CHECK(kw_thread_preempt_once(&threads[0]) == KW_ENODEV);
#endif
#if NCORES > 1
    kw_sched_boot_mask(1);
#endif
    /* The boot thread can still create work between probing the CPUs and starting the scheduler.
     * 코어 기동 확인 후 스케줄러 시작 전에도 부트 코드가 스레드를 만들 수 있다. */
    CHECK(kw_thread_create(&threads[NCORES], "later", boot_worker, NULL, stacks[NCORES],
                           sizeof stacks[NCORES], 15, KW_AFFINITY_ANY) == KW_OK);
    for (i = 0; i <= NCORES; i++)
        CHECK(kw_thread_get_affinity(&threads[i]) == 1);
}

static void test_assignment(void)
{
    kw_thread_info_t info;
    uint32_t i;
    for (i = 0; i <= NCORES; ++i)
        CHECK(kw_thread_join(&threads[i], KW_FOREVER) == KW_OK);
    CHECK(KW_CFG_TIME_SLICE_TICKS == 1 && KW_CFG_SMP_AUTO_MIGRATE == 0);
    CHECK(kw_thread_get_affinity(NULL) == 0);
    CHECK(kw_thread_set_affinity(NULL, 0) == KW_EINVAL);
    CHECK(kw_thread_set_affinity(NULL, KW_CORE(0)) == KW_OK);
#if NCORES > 2
    /* A rejected move must not consume the next turn among equally idle CPUs.
     * 거절한 이동은 부하가 같은 코어들의 배정 순서에 영향을 주지 않는다. */
    kw_key_t key = kw_arch_irq_save();
    int rc = kw_thread_set_affinity(NULL, KW_CORE(1) | KW_CORE(2));
    kw_arch_irq_restore(key);
    CHECK(rc == KW_EISR && kw_core_id() == 0);
    CHECK(kw_thread_set_affinity(NULL, KW_CORE(1) | KW_CORE(2)) == KW_OK);
    CHECK(kw_core_id() == 1);
    CHECK(kw_thread_set_affinity(NULL, KW_CORE(0)) == KW_OK);
#endif
    CHECK(kw_thread_set_affinity(NULL, KW_CORE(0) | KW_CORE(NCORES - 1u)) == KW_OK);
    CHECK(kw_core_id() == NCORES - 1u);
    CHECK(kw_thread_get_info(kw_thread_self(), &info) == KW_OK);
    CHECK(info.affinity == KW_CORE(NCORES - 1u));
    CHECK(kw_thread_sleep(2) == KW_OK);
    CHECK(kw_core_id() == NCORES - 1u);
}

static void low(void *arg)
{
    (void)arg;
    phase = 1;
    kw_thread_yield();
    phase = 2;
}

static void test_grant(void)
{
    kw_thread_t *t = &threads[NCORES];
    CHECK(kw_thread_create(t, "low", low, NULL, stacks[NCORES], sizeof stacks[0], 20,
                           KW_CORE(kw_core_id())) == KW_OK);
#if KW_CFG_TICK_HZ < 500
    CHECK(kw_thread_preempt_once(t) == KW_ENOTSUP);
    CHECK(phase == 0);
#else
    kw_sched_lock();
    CHECK(kw_thread_preempt_once(t) == KW_OK);
    CHECK(kw_thread_preempt_once(t) == KW_EBUSY);
    CHECK(kw_thread_set_priority(t, 19) == KW_OK);
    CHECK(kw_thread_preempt_once(t) == KW_OK);
    CHECK(kw_thread_set_affinity(t, KW_CORE(kw_core_id())) == KW_OK);
    kw_sched_unlock();
    CHECK(phase == 0);
    CHECK(kw_thread_preempt_once(t) == KW_OK);
    CHECK(phase == 1 && t->prio == 19 && t->base_prio == 19);
#endif
    CHECK(kw_thread_join(t, KW_FOREVER) == KW_OK);
    CHECK(phase == 2);
}

void kw_test_area_init(void) {}

KW_TESTS_BEGIN
    KW_TEST(test_assignment)
    KW_TEST(test_grant)
KW_TESTS_END

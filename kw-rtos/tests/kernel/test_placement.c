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

/* A lone worker must not take the global scheduler lock on every RR tick.
 * 한 코어에 실행할 스레드가 하나뿐이면 시간 할당마다 전역 잠금을 잡지 않는다. */
static void test_uncontended_tick(void)
{
#if NCORES > 1
    uint32_t core = NCORES - 1u, i, before, locks;
    kw_thread_info_t a, b;
    kw_key_t key;

    CHECK(kw_thread_set_affinity(NULL, KW_CORE(core)) == KW_OK);
    CHECK(kw_thread_get_info(kw_thread_self(), &a) == KW_OK);
    key = kw_arch_irq_save();
    CHECK(kw_cpus[core].ready_map == 0);
    before = kw_lock_stat;
    for (i = 0; i < 1024u; ++i)
        kw_tick_isr();
    locks = kw_lock_stat - before;
    kw_arch_irq_restore(key);
    CHECK(kw_thread_get_info(kw_thread_self(), &b) == KW_OK);
    CHECK(b.run_ticks >= a.run_ticks + 1024u && b.run_us >= a.run_us);
    CHECK(locks < 16u);   /* Other CPUs can advance time. / 다른 코어의 시간 처리는 허용한다. */

    /* A 32-bit carry must be visible immediately, and exactly once.
     * 32비트 누적값이 넘칠 때 경과 시간을 한 번만 합산한다. */
    key = kw_arch_irq_save();
    kw_thread_t *cur = kw_thread_self();
    struct kw_cpu *cpu = kw_cpu_ptr(core);
    uint64_t prior = cur->run_cycles;
    kw_arch_store(&cpu->local_cycles, UINT32_MAX - 1u);
    cpu->stamp = kw_arch_cycles_local() - 4u;
    kw_tick_isr();
    CHECK(cur->run_cycles >= prior + UINT32_MAX + 3u);
    CHECK(cpu->local_cycles == 0);
    kw_arch_irq_restore(key);
#endif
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
    KW_TEST(test_uncontended_tick)
    KW_TEST(test_grant)
KW_TESTS_END

/* What a trigger (kw/kw_trig.h) promises about memory: when that of the trigger is free, whose the links of a job are, and what
 * a group that is off keeps.
 *
 *   test_destroy_ready_waiter     a thread that was woken but has not run is still in kw_trig_wait(): KW_EBUSY
 *   test_destroy_blocked_waiter   the same for one whose frame never comes, until it has timed out and left
 *   test_destroy_job_waiter       the same in kw_trig_job_wait(), whose caller names no trigger
 *   test_destroy_twice            of two calls at a time one takes the trigger out of the register, and only that trigger
 *   test_destroy_cancel_before    kw_trig_cancel() has not looked at the owner yet: it finds none, and leaves the memory alone
 *   test_destroy_cancel_held      it has looked and holds the owner: the trigger does not go before it is done
 *   test_group_overrun            `count` and `missed` when frames are lost and the group is off in some of them
 *   test_group_last_run           a last run is kept while the group is off
 *   test_group_changes_twice      the list of the last lost frame decides for all of them
 *   test_links_at_free            another core takes the links of a job at the first moment at which it may
 *   test_bundle_over_end          the links of a job that was put into a bundle by its own function stay as they are
 *   test_stale_cancel, _run       a job that is with nobody any more leads no walk out of the bundle
 *   test_stale_single             a bundle of one job is refused like any other after another call has used the job
 *   test_add_after_post           an add behind a job that another call has posted leaves the line whole
 *   test_bundle_again             what must still work: a commit after a refused one, and jobs of a bundle that was left
 * 트리거(kw/kw_trig.h)의 메모리를 언제 해제할 수 있는지, 작업의 링크가 누구 소유인지, 꺼진 그룹이 무엇을 유지하는지 시험한다.
 * test_destroy_ready_waiter는 깨어났지만 아직 실행되지 않은 스레드가 kw_trig_wait() 안에 있으므로 KW_EBUSY다.
 * test_destroy_blocked_waiter는 프레임이 오지 않는 대기자가 시간 초과로 빠져나갈 때까지 같은 결과인지 확인한다.
 * test_destroy_job_waiter는 호출자가 트리거를 지정하지 않는 kw_trig_job_wait()에서 같은 검사를 한다. test_destroy_twice는 동시
 * 호출 두 개 중 하나가 해당 트리거만 등록부에서 제거하는지 본다. test_destroy_cancel_before는 kw_trig_cancel()이 소유자를 아직
 * 조회하지 않아 소유자가 없음을 확인하고 메모리를 그대로 두는 경우다. test_destroy_cancel_held는 이미 소유자를 확인해
 * 붙잡았으므로 작업이 끝날 때까지 트리거가 유지되는지 검사한다. test_group_overrun은 유실된 프레임 일부에서 그룹이 꺼진 경우의
 * `count`와 `missed`를 본다. test_group_last_run은 그룹이 꺼져도 마지막 실행이 남는지 확인한다. test_group_changes_twice는
 * 마지막 유실 프레임의 목록이 전체에 적용되는지 본다. test_links_at_free는 허용되는 즉시 다른 코어가 작업의 링크를 가져간다.
 * test_bundle_over_end는 작업 함수가 자신을 묶음에 넣었을 때 링크가 유지되는지 본다. test_stale_cancel과 _run은 더 이상
 * 소유자가 없는 작업을 따라 묶음 밖으로 나가지 않는지 검사한다. test_stale_single은 작업 하나인 묶음도 다른 호출이 작업을 쓰면
 * 똑같이 거부되는지 본다. test_add_after_post는 다른 호출이 등록한 작업 뒤에 항목을 추가해도 대기열이 온전한지 본다.
 * test_bundle_again은 거부 후 재커밋과 버려진 묶음의 작업이 계속 동작하는지 검사한다. */
#include "kw_test.h"
#include <kw/kw_trig.h>
#include <kw/kw_arch.h>
#include "devicetree_facts.h"

#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)
#define AWAIT_TICKS 20000u
/* Gives up, so that a defect fails and does not only run into the time limit.
 * 결함이 시간 초과 대신 검사 실패로 드러나도록 도중에 포기한다. */
#define AWAIT(cond) do { \
        uint32_t left_ = AWAIT_TICKS; \
        int met_; \
        while (!(met_ = (cond) ? 1 : 0) && left_-- != 0u) \
            (void)kw_thread_sleep(1); \
        CHECK(met_); \
    } while (0)

extern uint32_t kw_trig_walked;
uint32_t kw_trig_walked;                /* jobs that the trigger has visited with its lock held
                                         * 트리거가 잠금을 잡은 채 방문한 작업들 */

static kw_trig_t trig;
static kw_thread_t th;
static uint32_t stack[1024];
static uint32_t runs, nest;

int kw_soc_irq(uint32_t line)
{
    if (line != KW_DT_SOURCE_IRQ)
        return 0;
    kw_trig_fire(&trig);
    return 1;
}

static const kw_trig_cfg_t cfg = { .max_hard = 8, .max_soft = 8, .max_jobs = 32 };

static void begin(void)
{
    CHECK(kw_trig_init(&trig, &cfg) == KW_OK);
    CHECK(kw_arch_irq_enable(KW_DT_SOURCE_IRQ, KW_DT_SOURCE_IRQ_PRIO) == KW_OK);
    runs = nest = 0;
}

/* One frame from its interrupt, and those that start in it.
 * 해당 인터럽트가 시작한 프레임 하나와 그 안에서 시작하는 프레임들. */
static void frame(void)
{
    uint32_t n = kw_trig_frame(&trig) + 1u;

    kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
    CHECK(kw_trig_wait(&trig, n, AWAIT_TICKS) == KW_OK);
    CHECK(kw_trig_wait(&trig, kw_trig_frame(&trig), AWAIT_TICKS) == KW_OK);
}

static void count_run(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    runs++;
}

/* Lets `nest` frames start while it runs.
 * 실행되는 동안 프레임 `nest`개가 시작되게 한다. */
static void overrun(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    while (nest != 0u) {
        nest--;
        kw_trig_fire(c->trig);
    }
}

static void make(kw_trig_job_t *j, void (*fn)(const kw_trig_ctx_t *, void *), uint8_t mode, uint32_t flags, uint16_t period,
                 uint16_t count)
{
    kw_trig_ent_t e = { .fn = fn, .mode = mode, .flags = (uint8_t)flags };

    kw_trig_job_init(j, &e, period, count);
}

/* ---- the memory of the trigger -------------------------------------------
 * 트리거 메모리 */
#define POISON 0x5A
static uint32_t returned;
static int result;

/* The memory is somebody else's after KW_OK: nothing may write to it.
 * KW_OK 이후에는 다른 쪽의 메모리이므로 아무도 쓰면 안 된다. */
static void give_away(void) { memset(&trig, POISON, sizeof(trig)); }
static int untouched(void)
{
    const uint8_t *p = (const uint8_t *)&trig;
    uint32_t i;

    for (i = 0; i < sizeof(trig); i++)
        if (p[i] != POISON) {
            printf("  the memory was written at offset %u\n", (unsigned)i);
            return 0;
        }
    return 1;
}

static void start(void (*fn)(void *), void *arg, uint8_t prio, uint32_t cores)
{
    PUT(returned, 0u);
    CHECK(kw_thread_create(&th, "t", fn, arg, stack, sizeof(stack), prio, cores) == KW_OK);
}

/* A thread is in a call that waits on the trigger, and is not going to run: destroy refuses until it has left.
 * 스레드가 트리거를 기다리는 호출 안에 있고 실행될 예정이 없다. 해당 호출에서 빠져나올 때까지 destroy가 거부한다. */
static void refused_until_left(int waiter_gets)
{
    int r = kw_trig_destroy(&trig);

    CHECK(r == KW_EBUSY && GET(returned) == 0u);
    if (r == KW_OK)
        give_away();
    CHECK(kw_thread_join(&th, AWAIT_TICKS) == KW_OK && result == waiter_gets);
    if (r == KW_OK)
        CHECK(untouched());
    else
        CHECK(kw_trig_destroy(&trig) == KW_OK);
}

#if NCORES == 1
static void wait_main(void *arg)
{
    result = kw_trig_wait(&trig, 1, (uint32_t)(uintptr_t)arg);
    PUT(returned, 1u);
}

static void test_destroy_ready_waiter(void)
{
    begin();
    start(wait_main, (void *)(uintptr_t)AWAIT_TICKS, 20, KW_AFFINITY_ANY);      /* less urgent than this thread
         * 이 스레드보다 우선순위가 낮다 */
    AWAIT(GET(trig.evt.nwait) == 1u);
    kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
    while (kw_trig_done(&trig) != 1u)
        kw_arch_cpu_relax();
    refused_until_left(KW_OK);
}

static void test_destroy_blocked_waiter(void)
{
    begin();
    start(wait_main, (void *)50, 20, KW_AFFINITY_ANY);
    AWAIT(GET(trig.evt.nwait) == 1u);
    refused_until_left(KW_ETIMEOUT);
}

void kw_trig_seam_owner(int place);
void kw_trig_seam_owner(int place) { (void)place; }
#else
#define CORE_OF(n) (1u << ((KW_CFG_IRQ_CORE + (n)) % NCORES))
static kw_trig_job_t held;
static uint32_t held_runs, held_go;

static void hold(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    PUT(held_runs, 1u);
    while (GET(held_go) == 0u)
        kw_arch_cpu_relax();
}

/* The function of `held` runs on the core of the interrupts until held_go; this thread has another core. No thread can sleep
 * then, if that core has the tick.
 * `held`의 함수는 held_go까지 인터럽트 코어에서 실행되고 이 스레드는 다른 코어를 쓴다. 인터럽트 코어가 틱을 담당하면 그동안
 * 어떤 스레드도 잠들 수 없다. */
static void hold_begin(void)
{
    CHECK(kw_thread_set_affinity(kw_thread_self(), CORE_OF(1)) == KW_OK);
    begin();
    PUT(held_runs, 0u);
    PUT(held_go, 0u);
    make(&held, hold, KW_TRIG_ISR, 0, 0, 0);
    CHECK(kw_trig_attach(&trig, &held, NULL) == KW_OK);
    kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
    while (GET(held_runs) == 0u)
        (void)kw_thread_yield();
}
static void hold_end(void)
{
    PUT(held_go, 1u);
    while (kw_trig_done(&trig) != 1u)               /* keeps the core, so that no other thread gets it
                                                     * 다른 스레드가 얻지 못하도록 코어를 계속 점유한다 */
        kw_arch_cpu_relax();
}

static void job_wait_main(void *arg)
{
    result = kw_trig_job_wait(arg, AWAIT_TICKS);
    PUT(returned, 1u);
}

static void test_destroy_job_waiter(void)
{
    hold_begin();
    start(job_wait_main, &held, 5, CORE_OF(1));
    while (GET(trig.evt.nwait) != 1u)
        (void)kw_thread_yield();
    CHECK(kw_thread_set_priority(&th, 20) == KW_OK);
    hold_end();
    CHECK(kw_trig_cancel(&held, NULL) == KW_TRIG_IDLE);
    refused_until_left(KW_OK);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
}

#define TWICE_ROUNDS 1000u
static uint32_t twice_go, twice_done;
static int twice_result;
static void destroy_main(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 1; i <= TWICE_ROUNDS; i++) {
        while (GET(twice_go) != i)
            kw_arch_cpu_relax();
        twice_result = kw_trig_destroy(&trig);
        PUT(twice_done, i);
    }
}

static void test_destroy_twice(void)
{
    static const kw_trig_cfg_t named = { .name = "twice", .max_hard = 1, .max_jobs = 1 };
    uint32_t i, lost = 0, both = 0, none = 0;

    CHECK(kw_thread_set_affinity(kw_thread_self(), CORE_OF(1)) == KW_OK);
    PUT(twice_go, 0u);
    PUT(twice_done, 0u);
    start(destroy_main, NULL, 5, CORE_OF(2));
    for (i = 1; i <= TWICE_ROUNDS; i++) {
        int r;

        CHECK(kw_trig_init(&trig, &named) == KW_OK);
        lost += kw_trig_find("twice") != &trig;
        PUT(twice_go, i);
        r = kw_trig_destroy(&trig);
        while (GET(twice_done) != i)
            kw_arch_cpu_relax();
        both += r == KW_OK && twice_result == KW_OK;
        none += r != KW_OK && twice_result != KW_OK;
        CHECK((r == KW_OK || r == KW_EINVAL) && (twice_result == KW_OK || twice_result == KW_EINVAL));
    }
    printf("  both took it out: %u, none: %u, a new one lost: %u\n", (unsigned)both, (unsigned)none, (unsigned)lost);
    CHECK(both == 0u && none == 0u && lost == 0u);
    CHECK(kw_thread_join(&th, AWAIT_TICKS) == KW_OK);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
}

/* kw_trig_cancel() stops at the place seam_at.
 * kw_trig_cancel()이 seam_at 위치에서 멈춘다. */
#define SPINS 20000u
void kw_trig_seam_owner(int place);
static uint32_t seam_at = 2, seam_in, seam_go, seam_met, seam_left;
void kw_trig_seam_owner(int place)
{
    uint32_t left;

    if (GET(seam_at) != (uint32_t)place)
        return;
    PUT(seam_at, 2u);
    PUT(seam_in, 1u);
    if (place == 0) {
        while (GET(seam_go) == 0u)
            kw_arch_cpu_relax();
        return;
    }
    /* A lock is held here, which may stop those who are waited for: both waits end by themselves.
     * 여기서 잡은 잠금이 기다리는 상대의 진행을 막을 수 있으므로 두 대기 모두 스스로 끝난다. */
    for (left = SPINS; GET(seam_go) == 0u && left != 0u; left--)
        kw_arch_cpu_relax();
    PUT(seam_met, GET(seam_go));
    for (left = SPINS; GET(seam_go) != 2u && left != 0u; left--)
        kw_arch_cpu_relax();
    PUT(seam_left, 1u);
}

static void cancel_main(void *arg)
{
    result = kw_trig_cancel(arg, NULL);
    PUT(returned, 1u);
}

static void cancel_until_seam(uint32_t place)
{
    hold_begin();
    PUT(seam_in, 0u);
    PUT(seam_go, 0u);
    PUT(seam_met, 0u);
    PUT(seam_left, 0u);
    PUT(seam_at, place);
    start(cancel_main, &held, 5, CORE_OF(2));
    while (GET(seam_in) == 0u)
        kw_arch_cpu_relax();
    hold_end();
}

static void cancel_end(void)
{
    AWAIT(GET(returned) == 1u);
    CHECK(result == KW_TRIG_IDLE && untouched());
    memset(&trig, 0, sizeof(trig));                 /* one that waits for the lock in there gets it
                                                     * 그 안에서 잠금을 기다리던 쪽이 잠금을 얻는다 */
    CHECK(kw_thread_join(&th, AWAIT_TICKS) == KW_OK);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
}

static void test_destroy_cancel_before(void)
{
    cancel_until_seam(0);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
    give_away();
    PUT(seam_go, 1u);
    cancel_end();
}

static void test_destroy_cancel_held(void)
{
    uint32_t i, met = 0;

    for (i = 0; i < 20u; i++) {
        uint32_t left;
        int r;

        cancel_until_seam(1);
        PUT(seam_go, 1u);
        r = kw_trig_destroy(&trig);
        left = GET(seam_left);
        PUT(seam_go, 2u);
        CHECK(r == KW_OK && left == 1u);            /* else the memory was free while kw_trig_cancel() was about to use it
                                                     * 그렇지 않다면 kw_trig_cancel()이 사용하려 할 때 메모리가 이미 해제된
                                                     * 것이다 */
        while (GET(seam_left) == 0u)
            kw_arch_cpu_relax();
        met += GET(seam_met);
        AWAIT(GET(returned) == 1u);
        give_away();
        cancel_end();
    }
    CHECK(met != 0u);                               /* the two have met / 둘이 만났다 */
}
#endif

/* ---- groups and lost frames ----------------------------------------------
 * 그룹과 유실된 프레임 */
static const kw_trig_set_t off = { NULL, 0, 0, 0 }, on = { NULL, 0, 0, 1u << 1 };
static kw_trig_job_t long_job, group_job;

/* Frame 1 has the list `first` and lasts until `lost` more have started, the first of them with the list `second`. In it the
 * job runs, of group 1 and with period 1; with `itself` its function is what takes so long.
 * 프레임 1은 `first` 목록을 쓰고 `lost`개의 프레임이 더 시작할 때까지 이어진다. 추가 프레임의 첫 번째는 `second` 목록을 쓴다.
 * 프레임 1에서 그룹 1, 주기 1인 작업이 실행된다. `itself`를 쓰면 작업 함수 자체가 그렇게 오래 걸린다. */
static void group_frames(const kw_trig_set_t *first, const kw_trig_set_t *second, uint32_t lost, uint16_t count, int itself)
{
    kw_trig_txn_t x;

    begin();
    CHECK(kw_trig_set_swap(&trig, first, NULL) == 0);
    make(&long_job, overrun, KW_TRIG_SOFT, KW_TRIG_F_FIRST, 0, 0);
    make(&group_job, itself ? overrun : count_run, KW_TRIG_SOFT, KW_TRIG_F_GROUP(1), 1, count);
    if (!itself)
        CHECK(kw_trig_attach(&trig, &long_job, NULL) == KW_OK);
    CHECK(kw_trig_attach(&trig, &group_job, NULL) == KW_OK);
    kw_trig_txn_begin(&x, &trig);
    kw_trig_txn_set(&x, second);
    CHECK(kw_trig_txn_commit(&x, 2, NULL) == KW_OK);
    nest = lost;
}

static int group_left(uint32_t count, uint32_t missed)
{
    int r = group_job.count == count && group_job.missed == missed && group_job.due == kw_trig_frame(&trig) + 1u &&
            group_job.trig == &trig && trig.n_jobs == 1u && trig.n_rep_soft == 1u;

    if (!r)
        printf("  count %u missed %u due %u in frame %u, not %u and %u\n", group_job.count, group_job.missed,
               (unsigned)group_job.due, (unsigned)kw_trig_frame(&trig), (unsigned)count, (unsigned)missed);
    return r;
}

static void group_end(void)
{
    (void)kw_trig_cancel(&group_job, NULL);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

static void test_group_overrun(void)
{
    static const struct {
        const kw_trig_set_t *first, *second;
        uint8_t lost, itself, count, missed;
    } c[] = {
        { &off, &off, 0, 0, 5, 0 }, { &off, &off, 1, 0, 5, 0 }, { &off, &off, 3, 0, 5, 0 },
        { &on, &off, 1, 1, 4, 0 },                  /* it runs in frame 1, and is off in the frame that is lost
                                                     * 프레임 1에서는 실행되고 유실된 프레임에서는 꺼진다 */
        { &off, &on, 1, 0, 4, 1 }, { &off, &on, 3, 0, 2, 3 },
        { &on, &on, 1, 0, 3, 2 }, { &on, &on, 3, 0, 1, 4 },     /* on throughout: dropped in frame 1, too
                                                                 * 계속 켜진 상태라 프레임 1에서도 버려진다 */
    };
    uint32_t i;

    for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        group_frames(c[i].first, c[i].second, c[i].lost, 5, c[i].itself);
        frame();
        CHECK(kw_trig_frame(&trig) == 1u + c[i].lost && runs == 0u);
        if (!group_left(c[i].count, c[i].missed)) {
            printf("  case %u\n", (unsigned)i);
            CHECK(!"the count of a job whose group is off");
        }
        group_end();
    }
}

static void test_group_last_run(void)
{
    group_frames(&off, &off, 1, 1, 0);
    frame();
    CHECK(group_left(1, 0) && runs == 0u);
    CHECK(kw_trig_set_swap(&trig, &on, NULL) == 0);
    frame();
    CHECK(runs == 1u && group_job.trig == NULL && group_job.missed == 0u && trig.n_jobs == 0u);
    group_end();
}

static void swap_to(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    CHECK(c->frame == 2u && kw_trig_set_swap(c->trig, &off, NULL) == 1);
}

static void test_group_changes_twice(void)
{
    kw_trig_job_t swapper;

    group_frames(&off, &on, 2, 5, 0);               /* frame 2: on, frame 3: off / 프레임 2에서는 켜고 프레임 3에서는 끈다 */
    make(&swapper, swap_to, KW_TRIG_ISR, 0, 0, 0);
    CHECK(kw_trig_post(&trig, &swapper, 2, NULL) == KW_OK);
    frame();
    CHECK(kw_trig_frame(&trig) == 3u && group_left(5, 0));
    group_end();
}

/* ---- the links of a job --------------------------------------------------
 * 작업의 링크 */
static kw_trig_txn_t taken;
static kw_trig_job_t link_job[3], *seam_want;
static int seam_r[2];

/* The kernel calls this with the lock of the trigger held, right behind the store that gives the links back.
 * 커널이 트리거 잠금을 잡은 상태에서 링크를 돌려주는 저장 연산 직후에 호출한다. */
void kw_trig_seam_free(kw_trig_job_t *j);
void kw_trig_seam_free(kw_trig_job_t *j)
{
    if (j != seam_want)
        return;
    seam_want = NULL;
    seam_r[0] = kw_trig_txn_add(&taken, j);
    seam_r[1] = kw_trig_txn_add(&taken, &link_job[2]);
}

static void links_at_free(uint8_t mode, uint32_t flags, int by_cancel)
{
    uint32_t i, n = by_cancel ? 1u : 2u;            /* runs before the bundle / 묶음보다 먼저 실행된다 */
    kw_trig_job_t *want = &link_job[by_cancel ? 0 : 1];

    begin();
    for (i = 0; i < 3u; i++)
        make(&link_job[i], count_run, mode, i == 1u ? flags : 0u, 0, 0);
    kw_trig_txn_begin(&taken, &trig);
    CHECK(kw_trig_attach(&trig, &link_job[0], NULL) == KW_OK && kw_trig_attach(&trig, &link_job[1], NULL) == KW_OK);
    seam_r[0] = seam_r[1] = 1;
    seam_want = want;
    if (by_cancel)
        CHECK(kw_trig_cancel(want, NULL) == KW_TRIG_REMOVED);
    frame();
    CHECK(runs == n && seam_want == NULL && seam_r[0] == KW_OK && seam_r[1] == KW_OK);
    CHECK(trig.n_jobs == 0u && trig.head == NULL && trig.tail == NULL && trig.run[0] == NULL && trig.soft[0] == NULL);
    CHECK(kw_trig_txn_commit(&taken, kw_trig_frame(&trig) + 1u, NULL) == KW_OK);
    frame();
    CHECK(runs == n + 2u && want->trig == NULL && link_job[2].trig == NULL);
    CHECK(trig.n_jobs == 0u && trig.head == NULL && trig.tail == NULL && trig.run[0] == NULL && trig.soft[0] == NULL);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

static void test_links_at_free(void)
{
    links_at_free(KW_TRIG_ISR, 0, 0);
    links_at_free(KW_TRIG_ISR, KW_TRIG_F_FIRST, 0);
    links_at_free(KW_TRIG_SOFT, 0, 0);
    links_at_free(KW_TRIG_SOFT, KW_TRIG_F_FIRST, 0);
    links_at_free(KW_TRIG_ISR, 0, 1);
    links_at_free(KW_TRIG_SOFT, 0, 1);
}

static void add_self(const kw_trig_ctx_t *c, void *arg)
{
    if (runs++ == 0u)
        CHECK(kw_trig_txn_add(&taken, c->job) == KW_OK && kw_trig_txn_add(&taken, arg) == KW_OK);
}

static void test_bundle_over_end(void)
{
    kw_trig_ent_t e = { .fn = add_self, .arg = &link_job[1], .mode = KW_TRIG_ISR };

    begin();
    kw_trig_job_init(&link_job[0], &e, 0, 0);
    make(&link_job[1], count_run, KW_TRIG_ISR, 0, 0, 0);
    kw_trig_txn_begin(&taken, &trig);
    CHECK(kw_trig_attach(&trig, &link_job[0], NULL) == KW_OK);
    frame();
    CHECK(runs == 1u && kw_trig_txn_commit(&taken, 2, NULL) == KW_OK);
    frame();
    CHECK(runs == 3u && trig.n_jobs == 0u);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

/* ---- bundles whose jobs another call has used ----------------------------
 * 다른 호출이 작업을 사용한 묶음 */
static kw_trig_job_t j1, j2, k;

static void begin_bundle(kw_trig_txn_t *x)
{
    begin();
    make(&j1, count_run, KW_TRIG_ISR, 0, 0, 0);
    make(&j2, count_run, KW_TRIG_ISR, 0, 0, 0);
    make(&k, count_run, KW_TRIG_ISR, 0, 0, 0);
    kw_trig_txn_begin(x, &trig);
    CHECK(kw_trig_txn_add(x, &j1) == KW_OK);
}

/* k stood behind j1 in the line. It is no job of the bundle, and its memory may be gone.
 * 대기열에서 k는 j1 뒤에 있었다. 묶음 소속 작업이 아니므로 메모리가 이미 사라졌을 수 있다. */
static void stale(int by_run)
{
    kw_trig_txn_t x;
    uint32_t walked;

    begin_bundle(&x);
    CHECK(kw_trig_txn_add(&x, &j2) == KW_OK);
    CHECK(kw_trig_attach(&trig, &j1, NULL) == KW_OK && kw_trig_attach(&trig, &k, NULL) == KW_OK);
    if (by_run)
        frame();
    else
        CHECK(kw_trig_cancel(&j1, NULL) == KW_TRIG_REMOVED && kw_trig_cancel(&k, NULL) == KW_TRIG_REMOVED);
    CHECK(j1.trig == NULL && k.trig == NULL && j1.next == NULL);
    walked = kw_trig_walked;
    CHECK(kw_trig_txn_commit(&x, kw_trig_frame(&trig) + 1u, NULL) == KW_EBUSY);
    CHECK(kw_trig_walked - walked == 1u && trig.n_jobs == 0u);      /* j1 only / j1만 해당한다 */
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}
static void test_stale_cancel(void) { stale(0); }
static void test_stale_run(void) { stale(1); }

static void test_stale_single(void)
{
    kw_trig_txn_t x;

    begin_bundle(&x);
    CHECK(kw_trig_attach(&trig, &j1, NULL) == KW_OK);
    frame();
    CHECK(runs == 1u && kw_trig_txn_commit(&x, 2, NULL) == KW_EBUSY && trig.n_jobs == 0u);
    CHECK(kw_trig_destroy(&trig) == KW_OK);

    begin_bundle(&x);
    CHECK(kw_trig_attach(&trig, &j1, NULL) == KW_OK && kw_trig_cancel(&j1, NULL) == KW_TRIG_REMOVED);
    CHECK(kw_trig_txn_commit(&x, 1, NULL) == KW_EBUSY && trig.n_jobs == 0u);
    CHECK(kw_trig_destroy(&trig) == KW_OK);

    begin_bundle(&x);
    make(&j1, count_run, KW_TRIG_ISR, 0, 0, 0);                     /* prepared again / 다시 준비했다 */
    CHECK(kw_trig_txn_commit(&x, 1, NULL) == KW_EBUSY && trig.n_jobs == 0u);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

static void test_add_after_post(void)
{
    kw_trig_txn_t x;

    begin_bundle(&x);
    CHECK(kw_trig_attach(&trig, &j1, NULL) == KW_OK && kw_trig_attach(&trig, &k, NULL) == KW_OK);
    CHECK(kw_trig_txn_add(&x, &j2) == KW_EBUSY && kw_trig_txn_commit(&x, 1, NULL) == KW_EBUSY);
    CHECK(trig.head == &j1 && j1.prev == NULL && j1.next == &k && k.prev == &j1 && k.next == NULL && trig.tail == &k);
    j1.next = &k;                                   /* a defect ends here, and not in the next frame
                                                     * 결함이 있으면 다음 프레임까지 가지 않고 여기서 끝난다 */
    frame();
    CHECK(runs == 2u && trig.n_jobs == 0u);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

static void test_bundle_again(void)
{
    kw_trig_txn_t x, y;

    begin_bundle(&x);
    frame();
    CHECK(kw_trig_txn_commit(&x, 1, NULL) == KW_ELATE);             /* that frame has started / 그 프레임은 이미 시작됐다 */
    CHECK(kw_trig_txn_commit(&x, 2, NULL) == KW_OK);
    frame();
    CHECK(runs == 1u);
    CHECK(kw_trig_txn_add(&x, &j1) == KW_OK && kw_trig_txn_add(&x, &j2) == KW_OK);
    CHECK(kw_trig_txn_commit(&x, 2, NULL) == KW_ELATE && kw_trig_txn_commit(&x, 3, NULL) == KW_OK);
    frame();
    CHECK(runs == 3u);
    /* This bundle is just left; its jobs go another way.
     * 이 묶음은 그냥 버리고 작업들은 다른 경로로 처리한다. */
    CHECK(kw_trig_txn_add(&x, &j1) == KW_OK && kw_trig_txn_add(&x, &j2) == KW_OK);
    CHECK(kw_trig_attach(&trig, &j1, NULL) == KW_OK);
    frame();
    CHECK(runs == 4u);
    kw_trig_txn_begin(&y, &trig);
    CHECK(kw_trig_txn_add(&y, &j2) == KW_OK && kw_trig_txn_add(&y, &j1) == KW_OK && kw_trig_txn_commit(&y, 5, NULL) == KW_OK);
    CHECK(trig.head == &j2 && trig.tail == &j1);
    frame();
    CHECK(runs == 6u && trig.n_jobs == 0u);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

KW_TESTS_BEGIN
#if NCORES == 1
    KW_TEST(test_destroy_ready_waiter)
    KW_TEST(test_destroy_blocked_waiter)
#else
    KW_TEST(test_destroy_job_waiter)
    KW_TEST(test_destroy_twice)
    KW_TEST(test_destroy_cancel_before)
    KW_TEST(test_destroy_cancel_held)
#endif
    KW_TEST(test_group_overrun)
    KW_TEST(test_group_last_run)
    KW_TEST(test_group_changes_twice)
    KW_TEST(test_links_at_free)
    KW_TEST(test_bundle_over_end)
    KW_TEST(test_stale_cancel)
    KW_TEST(test_stale_run)
    KW_TEST(test_stale_single)
    KW_TEST(test_add_after_post)
    KW_TEST(test_bundle_again)
KW_TESTS_END

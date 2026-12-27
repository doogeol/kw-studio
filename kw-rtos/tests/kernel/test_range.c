/* What the module loader asks of the kernel before it frees the memory of a module: no thread, no timer and no work
 * item of that memory is left, and no thread of somebody else comes back to an object in it.
 *
 *   test_module_range          whole unloads: a thread, a work queue with items, a timer in its callback, users outside
 *   test_range_borders         the object decides, or its stack, handler or callback; the end of a range is outside
 *   test_work_handed           an item whose worker has been woken and has not run yet is taken back, and it never runs
 *   test_mutex_count           a thread counts the mutexes it owns on every path by which it gets or loses one
 *   test_scan_mutex_holder     the scan ends no thread that owns a mutex, contended or not
 *   test_scan_spared           a thread that the scan met with mutexes in its hands ends when it has released them
 *   test_scan_hot_mutex        no thread dies with a mutex that it takes and releases all the time on another core
 *   test_two_callbacks         the purge of timers waits for the longer one of two callbacks, and looks again after it
 *   test_purge_reused_timer    the purge leaves a timer alone that its owner has stopped, and whose memory he uses again
 *   test_purge_reused_work     the same for a work item that comes back with a handler of somebody else
 *   test_timer_status          who waits for a timer gets its count from the one that wakes it
 *   test_scan_woken            a waiter that was woken but has not run yet still counts
 *   test_scan_give_up          the memory goes in the first moment in which nobody counts: a waiter whose time is up is
 *                              done with it by then
 *   test_waiter_count          a waiter that got what it waited for is no longer counted
 *   test_thread_list           the list holds copies: names, and the unused stack found in slices
 *   test_thread_list_ends      threads may end while the list is made
 *
 * A module is a block of memory here, as for the loader. A test that waits for something that must happen gives up
 * after AWAIT_TICKS, so that a kernel with a defect fails and does not only run into the time limit.
 * 모듈 로더가 모듈 메모리를 해제하기 전에 커널에 요구하는 조건이다. 해당 메모리의 스레드, 타이머, 작업 항목이 남지 않아야 하고
 * 다른 스레드도 그 안의 객체로 돌아오면 안 된다. test_module_range는 스레드, 항목이 있는 작업 큐, 콜백 실행 중인 타이머, 외부
 * 사용자가 있을 때 전체 언로드를 검사한다. test_range_borders는 객체 또는 그 스택, 핸들러, 콜백으로 범위를 판정하며 끝 주소는
 * 제외한다. test_work_handed는 작업 스레드가 깨어났지만 아직 실행 전인 항목을 회수해 절대 실행되지 않는지 본다.
 * test_mutex_count는 mutex를 얻고 잃는 모든 경로에서 스레드가 소유한 개수를 센다. test_scan_mutex_holder는 경합 여부와
 * 관계없이 mutex 소유 스레드를 종료하지 않는지 확인한다. test_scan_spared는 검사 때 mutex를 보유했던 스레드가 모두 해제하면
 * 종료되는지 본다. test_scan_hot_mutex는 다른 코어에서 mutex를 계속 얻고 놓는 스레드가 mutex를 가진 채 종료되지 않는지 본다.
 * test_two_callbacks는 타이머 정리가 두 콜백 중 긴 쪽까지 기다린 뒤 다시 검사하는지 확인한다. test_purge_reused_timer는
 * 소유자가 타이머를 멈추고 메모리를 재사용하면 정리 시 건드리지 않는지 본다. test_purge_reused_work는 다른 핸들러로 돌아온
 * 작업 항목에 대해 같은 검사를 한다. test_timer_status는 타이머 대기자가 깨우는 쪽에서 횟수를 받는지 검사한다.
 * test_scan_woken은 깨어났지만 아직 실행되지 않은 대기자도 센다. test_scan_give_up은 대기자가 0이 되는 즉시 메모리를 해제한다.
 * 그때는 시간 초과된 대기자도 사용을 마쳤어야 한다. test_waiter_count는 기다리던 것을 받으면 대기자 수에서 빠지는지 확인한다.
 * test_thread_list는 이름과 여러 구간으로 나눠 찾은 미사용 스택 정보의 사본이 목록에 담기는지 본다. test_thread_list_ends는
 * 목록 작성 중에 스레드가 끝나는 경우다. 로더와 마찬가지로 여기서 모듈은 하나의 메모리 블록이다. 반드시 일어나야 하는 일을
 * 기다리는 테스트는 AWAIT_TICKS 후 포기한다. 커널에 결함이 있으면 전체 시간 제한에 걸리기 전에 검사 실패로 끝내기 위해서다. */
#include <unistd.h>
#include "kw_test.h"
#include "kw_internal.h"
#include <kw/kw_work.h>

#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)
#define COUNT(x)  (void)__atomic_add_fetch(&(x), 1, __ATOMIC_SEQ_CST)
#define AWAIT_TICKS 20000u
/* Looks once per tick and stops at the first look that finds cond: what it finds later may be something else.
 * 틱마다 한 번 확인하고 cond가 처음 성립하면 멈춘다. 나중에는 결과가 다를 수 있다. */
#define AWAIT(cond) do { \
        uint32_t left_ = AWAIT_TICKS; \
        int met_; \
        while (!(met_ = (cond) ? 1 : 0) && left_--) \
            (void)kw_thread_sleep(1); \
        CHECK(met_); \
        if (!met_) \
            printf("  waited for: %s\n", #cond); \
    } while (0)

static kw_thread_t th[4];
static uint32_t stacks[4][1024];

static void start(int i, void (*fn)(void *), void *arg, uint8_t prio, uint32_t affinity)
{
    CHECK(kw_thread_create(&th[i], "t", fn, arg, stacks[i], sizeof(stacks[i]), prio, affinity) == KW_OK);
}

static void join(int i)
{
    CHECK(kw_thread_join(&th[i], AWAIT_TICKS) == KW_OK);
}

/* One pass of the loader: the timers first, because they start work, then the work, then the threads.
 * 로더의 한 번 순회다. 타이머가 작업을 시작시키므로 타이머, 작업, 스레드 순으로 처리한다. */
static uint32_t pass(uintptr_t lo, uintptr_t hi)
{
    uint32_t alive;

    (void)kw_timer_purge_range(lo, hi);
    alive = kw_work_purge_range(lo, hi) < 0;
    return alive + kw_thread_scan_range(lo, hi, 1);
}

/* Passes, one per tick, until two in a row have found nothing: the memory may be reused. 0 if that never comes.
 * 틱마다 한 번씩 순회해 두 번 연속 아무것도 없으면 메모리를 재사용할 수 있다. 끝까지 그런 경우가 없으면 0이다. */
static int clean(uintptr_t lo, uintptr_t hi, uint32_t most)
{
    uint32_t quiet = 0;

    while (quiet < 2u && most--) {
        quiet = pass(lo, hi) ? 0u : quiet + 1u;
        (void)kw_thread_sleep(1);
    }
    return quiet == 2u;
}

/* Purges the work until the answer is not "in the hands of a worker". A worker between two items of other owners gives
 * that answer too, for a moment.
 * "작업 스레드가 보유 중"이라는 응답이 사라질 때까지 작업을 정리한다. 소유자가 다른 항목 둘 사이에서도 잠깐 이 응답이 나올 수
 * 있다. */
static int purge_work(uintptr_t lo, uintptr_t hi)
{
    uint32_t left = AWAIT_TICKS;
    int r;

    while ((r = kw_work_purge_range(lo, hi)) == -1 && left--)
        (void)kw_thread_sleep(1);
    return r;
}

static void sleeper(void *arg) { (void)arg; (void)kw_thread_sleep(KW_FOREVER); }

/* ---- whole unloads -----------------------------------------------------
 * 전체 언로드 */
struct mod {
    kw_thread_t thread;
    uint32_t stack[1024];
    kw_workq_t wq;
    uint32_t wq_stack[1024];
    kw_timer_t timer;
    kw_work_t work[3];
    kw_sem_t own, gate, polled;
};
static struct mod *mod;
static volatile uint32_t cb_in, cb_out, wk_in, wk_go, wk_out, fw_runs;

static void mod_timer_cb(void *arg)
{
    COUNT(cb_in);
    usleep(1000);
    if (arg)                    /* a one-shot timer that starts itself again / 스스로 다시 시작하는 일회성 타이머 */
        (void)kw_timer_start((kw_timer_t *)arg, 1, 0);
    COUNT(cb_out);
}

static void mod_work(kw_work_t *w)
{
    (void)w;
    COUNT(wk_in);
    while (!GET(wk_go))
        (void)kw_thread_sleep(1);
    COUNT(wk_out);
}

static void fw_work(kw_work_t *w) { (void)w; COUNT(fw_runs); }
static void mod_main(void *arg) { (void)arg; (void)kw_sem_take(&mod->own, KW_FOREVER); }
static void fw_waiter(void *arg) { *(int *)arg = kw_sem_take(&mod->gate, KW_FOREVER); }

static void fw_poller(void *arg)
{
    kw_poll_event_t e;

    kw_poll_event_init(&e, KW_POLL_SEM, &mod->polled, 0);
    *(int *)arg = kw_poll(&e, 1, KW_FOREVER);
}

static void range_timer(uintptr_t lo, uintptr_t hi, int restarts_itself)
{
    uint32_t n;

    PUT(cb_in, 0);
    PUT(cb_out, 0);
    kw_timer_init(&mod->timer, mod_timer_cb, restarts_itself ? &mod->timer : NULL);
    CHECK(kw_timer_start(&mod->timer, 1, restarts_itself ? 0 : 1) == KW_OK);
    for (n = 0; NCORES > 1 && n < 100000u && !GET(cb_in); n++)
        usleep(20);             /* no sleep of the kernel: the callback holds the time up until it has returned
                                 * 콜백이 복귀해야 시간이 흐르므로 커널 sleep은 쓰지 않는다 */
    AWAIT(GET(cb_in));
    (void)kw_timer_purge_range(lo, hi);
    n = GET(cb_in);
    CHECK(GET(cb_out) == n);                    /* a callback that was running has been waited for
                                                 * 실행 중이던 콜백이 끝날 때까지 기다렸다 */
    (void)kw_thread_sleep(10);
    CHECK(GET(cb_in) == n && !mod->timer.to.active);
}

static void range_work(uintptr_t lo, uintptr_t hi)
{
    static kw_work_t fw;
    uint32_t i, before = GET(fw_runs);

    PUT(wk_in, 0);
    PUT(wk_out, 0);
    PUT(wk_go, 0);
    kw_work_init(&fw, fw_work);
    for (i = 0; i < 3; i++)
        kw_work_init(&mod->work[i], mod_work);
    /* A queue of the firmware loses the items of the range and nothing else.
     * 펌웨어 큐에서는 지정 범위의 항목만 사라진다. */
    CHECK(kw_work_submit(&kw_sys_workq, &mod->work[0]) == 1);
    AWAIT(GET(wk_in));
    CHECK(kw_work_submit(&kw_sys_workq, &mod->work[1]) == 1);
    CHECK(kw_work_submit(&kw_sys_workq, &fw) == 1);
    CHECK(kw_work_submit(&kw_sys_workq, &mod->work[2]) == 1);
    CHECK(kw_work_purge_range(lo, hi) == -1);           /* the first handler is still running / 첫 핸들러가 아직 실행 중이다 */
    CHECK(!mod->work[1].pending && !mod->work[2].pending && fw.pending);
    PUT(wk_go, 1);
    CHECK(purge_work(lo, hi) == 0 && GET(wk_in) == 1u && GET(wk_out) == 1u);
    CHECK(kw_workq_flush(&kw_sys_workq, KW_FOREVER) == KW_OK && GET(fw_runs) == before + 1u);
    /* A queue in the range loses all of them.
     * 범위 안의 큐에서는 모든 항목이 사라진다. */
    PUT(wk_go, 0);
    CHECK(kw_work_submit(&mod->wq, &mod->work[0]) == 1);
    AWAIT(GET(wk_in) == 2u);
    CHECK(kw_work_submit(&mod->wq, &fw) == 1);
    CHECK(kw_work_purge_range(lo, hi) == -1 && !fw.pending);
    PUT(wk_go, 1);
    CHECK(purge_work(lo, hi) == 0 && GET(wk_out) == 2u && GET(fw_runs) == before + 1u);
}

static void test_module_range(void)
{
    uint32_t round;

    for (round = 0; round < 20 && !kw_test_failures; round++) {
        int taken = 1, polled = 1;
        uintptr_t lo, hi;

        mod = (struct mod *)calloc(1, sizeof(*mod));
        lo = (uintptr_t)mod;
        hi = lo + sizeof(*mod);
        kw_sem_init(&mod->own, 0, 1);
        kw_sem_init(&mod->gate, 0, 1);
        kw_sem_init(&mod->polled, 0, 1);
        CHECK(kw_thread_create(&mod->thread, "mod", mod_main, NULL, mod->stack, sizeof(mod->stack), 9,
                               KW_AFFINITY_ANY) == KW_OK);
        CHECK(kw_workq_start(&mod->wq, "modq", mod->wq_stack, sizeof(mod->wq_stack), 9, KW_AFFINITY_ANY) == KW_OK);
        start(0, fw_waiter, &taken, 9, KW_AFFINITY_ANY);
        start(1, fw_poller, &polled, 9, KW_AFFINITY_ANY);
        AWAIT(kw_thread_scan_range(lo, hi, 0) == 4u);   /* two of its own, two that wait on its objects
                                                         * 자체 스레드 두 개와 그 객체들에서 기다리는 스레드 두 개 */
        if (NCORES > 1)                                 /* off the tick core, which runs the callback
                                                         * 콜백을 실행하는 틱 코어는 피한다 */
            CHECK(kw_thread_set_affinity(NULL, KW_CORE(1)) == KW_OK);
        range_timer(lo, hi, round & 1u);
        CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
        range_work(lo, hi);
        CHECK(kw_thread_scan_range(lo, hi, 0) == 4u);   /* without the flag nobody is ended
                                                         * 플래그 없이는 아무도 종료하지 않는다 */
        AWAIT(pass(lo, hi) == 2u);                      /* its own go, the others stay and wait
                                                         * 자체 스레드는 종료되고 다른 스레드는 남아 기다린다 */
        CHECK(!clean(lo, hi, 5));
        CHECK(kw_thread_state(&th[0]) == KW_THREAD_BLOCKED && kw_thread_state(&th[1]) == KW_THREAD_BLOCKED);
        CHECK(kw_sem_give(&mod->gate) == KW_OK);        /* the exit() of the module lets them go
                                                         * 모듈의 exit()가 이들을 풀어 준다 */
        CHECK(kw_sem_give(&mod->polled) == KW_OK);
        CHECK(clean(lo, hi, AWAIT_TICKS));
        memset(mod, 0x5A, sizeof(*mod));
        free(mod);
        join(0);
        join(1);
        CHECK(taken == KW_OK && polled == KW_OK);
    }
}

/* ---- what lies in a range ----------------------------------------------
 * 범위 안에 있는 것 */
static void nop_cb(void *arg) { (void)arg; }
static void joiner(void *arg) { (void)kw_thread_join((kw_thread_t *)arg, KW_FOREVER); }

#define FROM(p)       ((uintptr_t)(p))
#define BEHIND(p, n)  ((uintptr_t)(p) + (n))

static void test_range_borders(void)
{
    static kw_timer_t tm;
    static kw_work_t hold, item;

    /* threads: by control block or stack
     * 스레드는 제어 블록이나 스택을 기준으로 한다 */
    start(0, sleeper, NULL, 9, KW_AFFINITY_ANY);
    AWAIT(kw_thread_state(&th[0]) == KW_THREAD_SLEEPING);
    CHECK(kw_thread_scan_range(FROM(&th[0]) - 64u, FROM(&th[0]), 1) == 0u);
    CHECK(kw_thread_scan_range(FROM(&th[0]) + 1u, BEHIND(&th[0], sizeof(th[0])), 1) == 0u);
    CHECK(kw_thread_scan_range(FROM(&th[0]), FROM(&th[0]), 1) == 0u);
    CHECK(kw_thread_scan_range(FROM(&th[0]), FROM(&th[0]) + 1u, 0) == 1u);
    CHECK(kw_thread_scan_range(FROM(stacks[0]), FROM(stacks[1]), 0) == 1u);
    CHECK(kw_thread_state(&th[0]) == KW_THREAD_SLEEPING);
    AWAIT(kw_thread_scan_range(FROM(stacks[0]), FROM(stacks[1]), 1) == 0u);
    CHECK(kw_thread_state(&th[0]) == KW_THREAD_DEAD);
    /* never the caller
     * 호출자는 절대 포함하지 않는다 */
    CHECK(kw_thread_scan_range(FROM(kw_thread_self()), FROM(kw_thread_self()) + 1u, 1) == 1u);
    /* a thread that waits for the end of one in the range
     * 범위 안의 스레드가 끝나기를 기다리는 스레드 */
    start(1, sleeper, NULL, 9, KW_AFFINITY_ANY);
    start(0, joiner, &th[1], 9, KW_AFFINITY_ANY);
    AWAIT(kw_thread_scan_range(FROM(&th[1]), BEHIND(&th[1], sizeof(th[1])), 0) == 2u);
    CHECK(clean(FROM(&th[1]), BEHIND(&th[1], sizeof(th[1])), AWAIT_TICKS));
    join(0);
    /* timers: by object or callback
     * 타이머는 객체나 콜백을 기준으로 한다 */
    kw_timer_init(&tm, nop_cb, NULL);
    CHECK(kw_timer_start(&tm, 1000000, 0) == KW_OK);
    CHECK(kw_timer_purge_range(FROM(&tm) - 64u, FROM(&tm)) == 0u);
    CHECK(kw_timer_purge_range(FROM(&tm) + 1u, FROM(&tm) + 2u) == 0u && tm.to.active);
    CHECK(kw_timer_purge_range(FROM(&tm), FROM(&tm) + 1u) == 1u && !tm.to.active);
    CHECK(kw_timer_start(&tm, 1000000, 0) == KW_OK);
    CHECK(kw_timer_purge_range((uintptr_t)nop_cb, (uintptr_t)nop_cb + 1u) == 1u && !tm.to.active);
    /* work: by item or handler; the handler that runs belongs to nobody in the range
     * 작업은 항목이나 핸들러를 기준으로 한다. 실행 중인 핸들러는 범위 안의 어느 쪽에도 속하지 않는다 */
    PUT(wk_in, 0);
    PUT(wk_go, 0);
    kw_work_init(&hold, mod_work);
    kw_work_init(&item, fw_work);
    CHECK(kw_work_submit(&kw_sys_workq, &hold) == 1);
    AWAIT(GET(wk_in));
    CHECK(kw_work_submit(&kw_sys_workq, &item) == 1);
    CHECK(kw_work_purge_range(FROM(&item) + 1u, FROM(&item) + 2u) == 0 && item.pending);
    CHECK(kw_work_purge_range(FROM(&item), FROM(&item) + 1u) == 1 && !item.pending);
    CHECK(kw_work_submit(&kw_sys_workq, &item) == 1);
    CHECK(kw_work_purge_range((uintptr_t)fw_work, (uintptr_t)fw_work + 1u) == 1 && !item.pending);
    CHECK(kw_work_purge_range(FROM(&hold), FROM(&hold) + 1u) == -1);
    CHECK(kw_work_purge_range((uintptr_t)mod_work, (uintptr_t)mod_work + 1u) == -1);
    PUT(wk_go, 1);
    CHECK(kw_workq_flush(&kw_sys_workq, KW_FOREVER) == KW_OK);
}

/* ---- an item whose worker has been woken ---------------------------------
 * 작업 스레드가 깨어난 항목 */
static void test_work_handed(void)
{
    static kw_work_t item;
    uintptr_t lo = FROM(&item), hi = BEHIND(&item, sizeof(item));
    uint32_t before = GET(fw_runs);

    kw_work_init(&item, fw_work);
    AWAIT(GET(kw_sys_workq.thread.waitq) == &kw_sys_workq.queue.waitq);
    CHECK(kw_work_purge_range(lo, hi) == 0);            /* the worker waits with empty hands
                                                         * 작업 스레드가 아무것도 들지 않고 기다린다 */
    CHECK(kw_thread_suspend(&kw_sys_workq.thread) == KW_OK);
    CHECK(kw_work_submit(&kw_sys_workq, &item) == 1);   /* the worker is woken, but parked
                                                         * 작업 스레드가 깨어났지만 일시 중지 상태다 */
    CHECK(kw_work_purge_range(lo, hi) == -1);           /* takes the item back, but cannot know what the worker holds
                                                         * 항목을 회수해도 작업 스레드가 무엇을 들고 있는지는 알 수 없다 */
    CHECK(!item.pending);
    (void)kw_thread_sleep(3);
    CHECK(kw_work_purge_range(lo, hi) == -1 && GET(fw_runs) == before);
    CHECK(kw_thread_resume(&kw_sys_workq.thread) == KW_OK);
    CHECK(purge_work(lo, hi) == 0 && GET(fw_runs) == before);
}

/* ---- mutexes -----------------------------------------------------------
 * mutex 검사 */
static kw_mutex_t fw_mutex, m2;
static volatile uint32_t held, let_go;

static void mutex_user(void *arg)
{
    (void)arg;
    (void)kw_mutex_lock(&fw_mutex, KW_FOREVER);
    PUT(held, 1);
    while (!GET(let_go))
        (void)kw_thread_sleep(1);
    (void)kw_mutex_unlock(&fw_mutex);
    (void)kw_thread_sleep(KW_FOREVER);
}

static void test_mutex_count(void)
{
    const kw_thread_t *me = kw_thread_self();
    static kw_cond_t c;

    kw_mutex_init(&fw_mutex);
    kw_mutex_init(&m2);
    kw_cond_init(&c);
    CHECK(me->mutexes == 0u);
    CHECK(kw_mutex_lock(&fw_mutex, KW_NO_WAIT) == KW_OK && me->mutexes == 1u);
    CHECK(kw_mutex_lock(&fw_mutex, KW_FOREVER) == KW_OK && me->mutexes == 1u);      /* nested: one mutex
         * 중첩해도 mutex는 하나다 */
    CHECK(kw_mutex_lock(&m2, KW_FOREVER) == KW_OK && me->mutexes == 2u);
    CHECK(kw_cond_wait(&c, &fw_mutex, 3) == KW_ETIMEOUT && me->mutexes == 2u);      /* released and taken again
         * 놓고 다시 잡았다 */
    CHECK(kw_mutex_unlock(&fw_mutex) == KW_OK && me->mutexes == 2u);
    CHECK(kw_mutex_unlock(&fw_mutex) == KW_OK && me->mutexes == 1u);
    CHECK(kw_mutex_unlock(&fw_mutex) == KW_EPERM && me->mutexes == 1u);
    CHECK(kw_mutex_unlock(&m2) == KW_OK && me->mutexes == 0u);
    /* handed over by another thread, and not taken in time
     * 다른 스레드에서 넘겨받은 경우와 제때 얻지 못한 경우 */
    PUT(held, 0);
    PUT(let_go, 0);
    start(3, mutex_user, NULL, 9, KW_AFFINITY_ANY);
    AWAIT(GET(held));
    CHECK(kw_mutex_lock(&fw_mutex, KW_NO_WAIT) == KW_EAGAIN && me->mutexes == 0u);
    CHECK(kw_mutex_lock(&fw_mutex, 3) == KW_ETIMEOUT && me->mutexes == 0u);
    CHECK(GET(th[3].mutexes) == 1u);
    PUT(let_go, 1);
    CHECK(kw_mutex_lock(&fw_mutex, AWAIT_TICKS) == KW_OK && me->mutexes == 1u);
    AWAIT(GET(th[3].mutexes) == 0u);
    CHECK(kw_mutex_unlock(&fw_mutex) == KW_OK && me->mutexes == 0u);
    CHECK(kw_thread_abort(&th[3]) == KW_OK);
    join(3);
}

static void test_scan_mutex_holder(void)
{
    uintptr_t lo = FROM(&th[3]), hi = BEHIND(&th[3], sizeof(th[3]));
    uint32_t i;

    kw_mutex_init(&fw_mutex);
    PUT(held, 0);
    PUT(let_go, 0);
    start(3, mutex_user, NULL, 9, KW_AFFINITY_ANY);
    AWAIT(GET(held));                                   /* nobody waits for the mutex / mutex를 기다리는 쪽이 없다 */
    for (i = 0; i < 10; i++) {
        CHECK(kw_thread_scan_range(lo, hi, 1) == 1u && kw_thread_state(&th[3]) != KW_THREAD_DEAD);
        (void)kw_thread_sleep(1);
    }
    CHECK(kw_mutex_lock(&fw_mutex, 3) == KW_ETIMEOUT);  /* somebody has waited / 기다린 쪽이 있었다 */
    CHECK(kw_thread_scan_range(lo, hi, 1) == 1u && kw_thread_state(&th[3]) != KW_THREAD_DEAD);
    PUT(let_go, 1);
    CHECK(kw_mutex_lock(&fw_mutex, AWAIT_TICKS) == KW_OK);
    CHECK(clean(lo, hi, AWAIT_TICKS));                  /* its count is back at 0 / 개수가 다시 0이다 */
    join(3);
    /* waiting for a mutex is not owning one: it goes, and the mutex forgets it
     * mutex를 기다리는 것은 소유가 아니므로 스레드는 종료되고 mutex에서 해당 스레드가 빠진다 */
    start(3, mutex_user, NULL, 9, KW_AFFINITY_ANY);
    AWAIT(GET(fw_mutex.nwait) == 1u);
    CHECK(clean(lo, hi, AWAIT_TICKS));
    join(3);
    CHECK(fw_mutex.nwait == 0u && kw_mutex_unlock(&fw_mutex) == KW_OK && !fw_mutex.owner);
}

static volatile uint32_t releases;

static void spared_user(void *arg)
{
    (void)arg;
    (void)kw_mutex_lock(&fw_mutex, KW_FOREVER);
    (void)kw_mutex_lock(&m2, KW_FOREVER);
    PUT(held, 1);
    while (!GET(let_go)) {
        if (NCORES > 1)
            (void)kw_tick_get();        /* on its core all the time / 계속 자기 코어에서 실행한다 */
        else
            (void)kw_thread_sleep(1);
    }
    (void)kw_mutex_unlock(&fw_mutex);
    COUNT(releases);
    (void)kw_mutex_unlock(&m2);
    COUNT(releases);
    (void)kw_thread_sleep(KW_FOREVER);
}

/* One scan is enough. Many of them may never meet a thread without a mutex that uses one in step with the tick.
 * 한 번의 검사로 충분하다. 스레드가 틱에 맞춰 mutex를 쓰면 여러 번 검사해도 mutex를 놓은 순간을 한 번도 못 볼 수 있다. */
static void test_scan_spared(void)
{
    kw_mutex_init(&fw_mutex);
    kw_mutex_init(&m2);
    PUT(held, 0);
    PUT(let_go, 0);
    PUT(releases, 0);
    start(3, spared_user, NULL, 9, KW_AFFINITY_ANY);
    AWAIT(GET(held));
    CHECK(kw_thread_scan_range(FROM(&th[3]), BEHIND(&th[3], sizeof(th[3])), 1) == 1u);
    (void)kw_thread_sleep(5);
    CHECK(kw_thread_state(&th[3]) != KW_THREAD_DEAD && kw_mutex_lock(&m2, KW_NO_WAIT) == KW_EAGAIN);
    PUT(let_go, 1);
    join(3);
    CHECK(GET(releases) == 1u && !fw_mutex.owner && !m2.owner);
    /* contended: the mutex goes to the one that waits, and the count is right again
     * 경합하면 mutex가 대기자에게 넘어가고 개수도 다시 맞는다 */
    PUT(held, 0);
    PUT(let_go, 0);
    start(3, spared_user, NULL, 9, KW_AFFINITY_ANY);
    AWAIT(GET(held));
    CHECK(kw_thread_scan_range(FROM(&th[3]), BEHIND(&th[3], sizeof(th[3])), 1) == 1u);
    CHECK(kw_mutex_lock(&m2, 3) == KW_ETIMEOUT);
    PUT(let_go, 1);
    CHECK(kw_mutex_lock(&m2, AWAIT_TICKS) == KW_OK && kw_thread_self()->mutexes == 1u);
    join(3);
    CHECK(kw_mutex_unlock(&m2) == KW_OK && GET(releases) == 2u);
}

static void hot_user(void *arg)
{
    (void)arg;
    for (;;) {
        (void)kw_mutex_lock(&fw_mutex, KW_FOREVER);
        (void)kw_mutex_unlock(&fw_mutex);
    }
}

static void test_scan_hot_mutex(void)
{
    uintptr_t lo = FROM(&th[3]), hi = BEHIND(&th[3], sizeof(th[3]));
    uint32_t round, bad = 0;

    for (round = 0; round < 300 && !kw_test_failures; round++) {
        kw_mutex_init(&fw_mutex);
        start(3, hot_user, NULL, 11, KW_AFFINITY_ANY);
        if (round & 1u)
            (void)kw_thread_sleep(1);
        AWAIT(kw_thread_scan_range(lo, hi, 1) == 0u);
        bad += fw_mutex.owner != NULL;
        join(3);
    }
    CHECK(bad == 0);
}

/* ---- timers ------------------------------------------------------------
 * 타이머 */
static volatile uint32_t long_in, long_go, short_ran;

static void long_cb(void *arg)
{
    PUT(long_in, 1);
    while (!GET(long_go))
        usleep(50);
    if (arg)
        (void)kw_timer_start((kw_timer_t *)arg, 1000000, 0);
    PUT(long_in, 0);
}

static void short_cb(void *arg) { (void)arg; PUT(short_ran, 1); }
static void long_release(void *arg) { (void)arg; usleep(4000); PUT(long_go, 1); }

static void test_two_callbacks(void)
{
    static kw_timer_t tl, ts;
    uint32_t round;

    if (NCORES < 3)
        return;                         /* the tick core in the long callback, this thread, the one that ends it
                                         * 긴 콜백을 실행하는 틱 코어, 이 스레드, 콜백을 끝내는 스레드 */
    CHECK(kw_thread_set_affinity(NULL, KW_CORE(1)) == KW_OK);
    for (round = 0; round < 10; round++) {
        const uint32_t again = round & 1u;      /* the long one starts its timer again before it returns
                                                 * 긴 콜백이 복귀하기 전에 타이머를 다시 시작한다 */
        PUT(long_in, 0);
        PUT(long_go, 0);
        PUT(short_ran, 0);
        kw_timer_init(&tl, long_cb, again ? &tl : NULL);
        kw_timer_init(&ts, short_cb, NULL);
        CHECK(kw_timer_start(&tl, 1, 0) == KW_OK);
        while (!GET(long_in))           /* it runs on the tick core and stops the time: no sleep here
                                         * 틱 코어에서 실행돼 시간을 멈추므로 여기서 sleep을 쓰면 안 된다 */
            usleep(50);
        CHECK(kw_timer_start(&ts, 1, 0) == KW_OK);
        kw_tick_advance(2);             /* the second callback, on this core / 이 코어에서 실행되는 두 번째 콜백 */
        CHECK(GET(short_ran) == 1u && GET(long_in) == 1u);
        start(2, long_release, NULL, 5, KW_CORE(2));
        CHECK(kw_timer_purge_range(FROM(&tl), BEHIND(&tl, sizeof(tl))) == again);
        CHECK(GET(long_go) == 1u && GET(long_in) == 0u && !tl.to.active);
        join(2);
    }
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
}

/* Objects of the firmware that lead into the module only by a function. Their owner on another core may give up the memory
 * as soon as he has stopped them, so the purge must be done with an object before it lets go of the lock under which it
 * has found it.
 * 함수만 모듈을 가리키는 펌웨어 객체들이다. 다른 코어의 소유자가 객체를 멈추자마자 메모리를 반환할 수 있다. 따라서 정리할 때는
 * 객체를 찾을 때 잡은 잠금을 풀기 전에 해당 객체 처리를 마쳐야 한다. */
static volatile uint32_t reuse_stop, reuse_rounds, reuse_bad;
static void outside_cb(void *arg) { (void)arg; }

static void timer_reuser(void *arg)
{
    kw_timer_t tm;
    kw_node_t other;                    /* what a wrong removal from a list would write to
                                         * 목록에서 잘못 제거하면 쓰게 될 위치 */
    uint32_t i;

    (void)arg;
    while (!GET(reuse_stop)) {
        kw_timer_init(&tm, outside_cb, NULL);
        (void)kw_timer_start(&tm, 1000000, 7);
        for (i = 0; i < reuse_rounds % 64u; i++)
            kw_arch_cpu_relax();
        (void)kw_timer_stop(&tm);
        tm.to.active = 1;               /* the memory is something else now / 이제 이 메모리는 다른 용도로 쓴다 */
        tm.to.node.next = tm.to.node.prev = &other;
        other.next = other.prev = &tm.to.node;
        PUT(tm.period, 0x5A5A5A5Au);
        for (i = 0; i < 200u; i++)
            kw_arch_cpu_relax();
        if (GET(tm.period) != 0x5A5A5A5Au || GET(other.next) != &tm.to.node)
            COUNT(reuse_bad);
        COUNT(reuse_rounds);
    }
}

static void test_purge_reused_timer(void)
{
    const uintptr_t fn = (uintptr_t)outside_cb;

    if (NCORES < 2)
        return;
    PUT(reuse_stop, 0);
    PUT(reuse_rounds, 0);
    PUT(reuse_bad, 0);
    CHECK(kw_thread_set_affinity(NULL, KW_CORE(0)) == KW_OK);
    start(0, timer_reuser, NULL, 10, KW_CORE(NCORES - 1u));
    while (GET(reuse_rounds) < 20000u && !GET(reuse_bad))
        (void)kw_timer_purge_range(fn, fn + 1u);
    PUT(reuse_stop, 1);
    join(0);
    CHECK(reuse_bad == 0);
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
}

/* The worker is busy with a handler that waits, so items stay in the queue until somebody takes them back.
 * 작업 스레드가 대기하는 핸들러를 실행 중이므로 회수할 때까지 항목이 큐에 남는다. */
static kw_sem_t busy_end;
static void busy_work(kw_work_t *w) { (void)w; (void)kw_sem_take(&busy_end, KW_FOREVER); }
static void outside_work(kw_work_t *w) { (void)w; }
static void returned_work(kw_work_t *w) { (void)w; }

static void work_reuser(void *arg)
{
    kw_workq_t *wq = (kw_workq_t *)arg;
    kw_work_t w;
    uint32_t i;

    while (!GET(reuse_stop)) {
        kw_work_init(&w, outside_work);
        (void)kw_work_submit(wq, &w);
        for (i = 0; i < reuse_rounds % 64u; i++)
            kw_arch_cpu_relax();
        (void)kw_work_cancel(wq, &w);                   /* 0: the purge has it already / 0이면 정리 작업이 이미 가져갔다 */
        kw_work_init(&w, returned_work);
        (void)kw_work_submit(wq, &w);
        for (i = 0; i < 200u; i++)
            kw_arch_cpu_relax();
        if (!GET(w.pending) || kw_work_cancel(wq, &w) != 1)
            COUNT(reuse_bad);                           /* taken for the one that was there before
                                                         * 전에 있던 항목으로 잘못 본다 */
        COUNT(reuse_rounds);
    }
}

static void test_purge_reused_work(void)
{
    static kw_workq_t wq;
    static uint32_t wq_stack[1024];
    static kw_work_t busy;
    const uintptr_t fn = (uintptr_t)outside_work;

    if (NCORES < 2)
        return;
    PUT(reuse_stop, 0);
    PUT(reuse_rounds, 0);
    PUT(reuse_bad, 0);
    kw_sem_init(&busy_end, 0, 1);
    CHECK(kw_workq_start(&wq, "reuse", wq_stack, sizeof(wq_stack), 9, KW_AFFINITY_ANY) == KW_OK);
    kw_work_init(&busy, busy_work);
    CHECK(kw_work_submit(&wq, &busy) == 1);
    AWAIT(GET(wq.running) == busy_work && GET(wq.thread.waitq) == &busy_end.waitq);
    CHECK(kw_thread_set_affinity(NULL, KW_CORE(0)) == KW_OK);
    start(0, work_reuser, &wq, 10, KW_CORE(NCORES - 1u));
    while (GET(reuse_rounds) < 20000u && !GET(reuse_bad))
        (void)kw_work_purge_range(fn, fn + 1u);
    PUT(reuse_stop, 1);
    join(0);
    CHECK(reuse_bad == 0);
    kw_sem_give(&busy_end);
    CHECK(kw_workq_flush(&wq, AWAIT_TICKS) == KW_OK);
    CHECK(kw_thread_abort(&wq.thread) == KW_OK && kw_thread_join(&wq.thread, AWAIT_TICKS) == KW_OK);
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
}

static struct { kw_timer_t tm; } tblk;

static void status_waiter(void *arg) { PUT(*(uint32_t *)arg, kw_timer_status_sync(&tblk.tm)); }

static void test_timer_status(void)
{
    uint32_t got[2] = { 99, 99 }, round;

    for (round = 0; round < 2; round++) {
        kw_timer_init(&tblk.tm, NULL, NULL);
        CHECK(kw_timer_start(&tblk.tm, 1000000, 0) == KW_OK);
        start(0, status_waiter, &got[0], 8, KW_AFFINITY_ANY);
        start(1, status_waiter, &got[1], 9, KW_AFFINITY_ANY);
        AWAIT(GET(th[0].waitq) == &tblk.tm.waitq && GET(th[1].waitq) == &tblk.tm.waitq);
        if (round == 0) {               /* the end of the time: the more urgent waiter gets the count
                                         * 시간이 끝나면 더 높은 우선순위의 대기자가 횟수를 받는다 */
            CHECK(kw_timer_start(&tblk.tm, 1, 0) == KW_OK);
            join(0);
            join(1);
            CHECK(got[0] == 1u && got[1] == 0u && kw_timer_status_get(&tblk.tm) == 0u);
        } else {                        /* stopped before: there is nothing to count / 미리 멈췄으므로 셀 것이 없다 */
            CHECK(kw_timer_purge_range(FROM(&tblk), BEHIND(&tblk, sizeof(tblk))) == 1u);
            memset(&tblk, 0x5A, sizeof(tblk));
            join(0);
            join(1);
            CHECK(got[0] == 0u && got[1] == 0u);
        }
    }
    kw_timer_init(&tblk.tm, NULL, NULL);
    CHECK(kw_timer_status_sync(&tblk.tm) == 0u);        /* does not run / 실행되지 않는다 */
}

/* ---- a waiter that has been woken and has not run ----------------------
 * 깨어났지만 아직 실행되지 않은 대기자 */
enum { W_GIVEN, W_TIMEOUT, W_MUTEX, W_RWLOCK, W_PIPE, W_POLL, W_TIMER, W_KINDS };
static struct {
    uint32_t pad[16];
    kw_sem_t sem;
    kw_mutex_t m;
    kw_rwlock_t rw;
    kw_timer_t tm;
    kw_pipe_t pipe;
    uint8_t pbuf[8];
    uint32_t pad2[16];
} wblk;
static volatile int wgot, whog_in, whog_stop;
#define W_TICKS 1000000u                /* until its wait times out: the test moves the time
                                         * 대기 시간이 만료될 때까지 테스트가 시간을 진행시킨다 */

static void wforeign(void *arg)
{
    kw_poll_event_t e;
    uint8_t b;
    int r;

    switch ((uintptr_t)arg) {
    case W_GIVEN:   r = kw_sem_take(&wblk.sem, KW_FOREVER); break;
    case W_TIMEOUT: r = kw_sem_take(&wblk.sem, W_TICKS); break;
    case W_MUTEX:   r = kw_mutex_lock(&wblk.m, W_TICKS); break;             /* gives up: looks at the owner again
         * 포기할 때 소유자를 다시 살핀다 */
    case W_RWLOCK:  r = kw_rwlock_write_lock(&wblk.rw, W_TICKS); break;     /* gives up: lets readers in
         * 포기할 때 읽기 대기자를 들여보낸다 */
    case W_PIPE:    r = kw_pipe_read(&wblk.pipe, &b, 1, W_TICKS); break;    /* looks into the pipe again
         * 파이프 안을 다시 살핀다 */
    case W_POLL:
        kw_poll_event_init(&e, KW_POLL_SEM, &wblk.sem, 0);
        r = kw_poll(&e, 1, W_TICKS);                                        /* unregisters, looks again
             * 등록을 해제하고 다시 살핀다 */
        break;
    default:        r = (int)kw_timer_status_sync(&wblk.tm); break;
    }
    PUT(wgot, r);
}

static void whog(void *arg)
{
    (void)arg;
    PUT(whog_in, 1);
    while (!GET(whog_stop))
        (void)kw_tick_get();
}

/* Every object in its first state; the mutex, read-write lock or timer is taken or runs, so that the waiter waits.
 * 모든 객체를 초기 상태로 둔다. 대기자가 기다리도록 mutex와 읽기 쓰기 잠금은 잡고 타이머는 실행한다. */
static void wblk_init(uintptr_t kind)
{
    memset(&wblk, 0, sizeof(wblk));
    kw_sem_init(&wblk.sem, 0, 1);
    kw_mutex_init(&wblk.m);
    kw_rwlock_init(&wblk.rw);
    kw_timer_init(&wblk.tm, NULL, NULL);
    kw_pipe_init(&wblk.pipe, wblk.pbuf, sizeof(wblk.pbuf));
    if (kind == W_MUTEX)
        CHECK(kw_mutex_lock(&wblk.m, KW_FOREVER) == KW_OK);
    if (kind == W_RWLOCK)
        CHECK(kw_rwlock_read_lock(&wblk.rw, KW_FOREVER) == KW_OK);
    if (kind == W_TIMER)
        CHECK(kw_timer_start(&wblk.tm, 1000000, 0) == KW_OK);
}

static void wblk_let_go(uintptr_t kind)
{
    if (kind == W_MUTEX)
        CHECK(kw_mutex_unlock(&wblk.m) == KW_OK);
    if (kind == W_RWLOCK)
        CHECK(kw_rwlock_unlock(&wblk.rw) == KW_OK);
}

static void test_scan_woken(void)
{
    uintptr_t lo = FROM(&wblk), hi = BEHIND(&wblk, sizeof(wblk)), kind;

    for (kind = 0; kind < W_KINDS && !kw_test_failures; kind++) {
        uint32_t i, changed = 0;
        int quiet;

        PUT(whog_in, 0);
        PUT(whog_stop, 0);
        PUT(wgot, -99);
        wblk_init(kind);
        start(0, wforeign, (void *)kind, 20, KW_CORE(0));
        AWAIT(kw_thread_scan_range(lo, hi, 0) == 1u);       /* it waits / 대기한다 */
        start(1, whog, NULL, 15, KW_CORE(0));
        AWAIT(GET(whog_in));                                /* from here on it gets no CPU time
                                                             * 여기부터는 CPU 시간을 받지 못한다 */
        if (kind == W_GIVEN)
            CHECK(kw_sem_give(&wblk.sem) == KW_OK);
        else if (kind != W_TIMER)
            kw_tick_advance(W_TICKS);
        CHECK(kind == W_TIMER || GET(th[0].state) == KW_THREAD_READY);
        /* It still counts, except the waiter of the timer: that one is done with the object at its wake-up, and
         * the memory may go while it has not run.
         * 타이머 대기자를 제외하고 계속 대기자로 센다. 타이머 대기자는 깨어날 때 객체 사용을 마치므로 아직 실행되지 않았어도
         * 메모리를 해제할 수 있다. */
        quiet = clean(lo, hi, 12);
        CHECK(quiet == (kind == W_TIMER));
        CHECK(GET(wgot) == -99);
        if (quiet)
            memset(&wblk, 0x5A, sizeof(wblk));
        wblk_let_go(kind);
        PUT(whog_stop, 1);
        if (!quiet) {
            CHECK(clean(lo, hi, AWAIT_TICKS));
            memset(&wblk, 0x5A, sizeof(wblk));
        }
        join(1);
        join(0);
        for (i = 0; i < sizeof(wblk) / sizeof(uint32_t); i++)
            changed += ((const uint32_t *)(const void *)&wblk)[i] != 0x5A5A5A5Au;
        CHECK(changed == 0);                                /* nobody has written to the freed memory
                                                             * 해제된 메모리에 아무도 쓰지 않았다 */
        CHECK(GET(wgot) == (kind == W_GIVEN || kind == W_TIMER ? 0 : KW_ETIMEOUT));
    }
}

/* The same without a pause: the memory goes at the first moment at which nobody counts any more, while the waiter is
 * on its way out of a wait that has timed out. The scan stands in the queue for the kernel lock all the time, so it
 * gets in wherever the waiter gives the lock back.
 * 같은 작업을 쉬지 않고 수행한다. 시간 초과된 대기자가 대기에서 빠져나오는 동안 대기자 수가 0이 되는 즉시 메모리를 해제한다.
 * 검사 쪽은 계속 커널 잠금 큐에 있어 대기자가 잠금을 놓을 때마다 진입한다. */
static void test_scan_give_up(void)
{
    static const uint8_t kinds[] = { W_TIMEOUT, W_MUTEX, W_RWLOCK, W_PIPE, W_POLL };
    uintptr_t lo = FROM(&wblk), hi = BEHIND(&wblk, sizeof(wblk));
    uint32_t round, i, changed = 0, given_up = 0;

    if (NCORES < 2)
        return;
    CHECK(kw_thread_set_affinity(NULL, KW_CORE(0)) == KW_OK);
    for (round = 0; round < 40u * sizeof(kinds); round++) {
        const uintptr_t kind = kinds[round % sizeof(kinds)];

        PUT(wgot, -99);
        wblk_init(kind);
        start(0, wforeign, (void *)kind, 9, KW_CORE(1));
        AWAIT(kw_thread_scan_range(lo, hi, 0) == 1u);
        kw_tick_advance(W_TICKS);
        while (kw_thread_scan_range(lo, hi, 0)) { }
        memset(&wblk, 0x5A, sizeof(wblk));
        if (kind == W_MUTEX) {          /* this thread forgets the mutex that it owned; an unlock would take time
                                         * 잠금을 풀면 시간이 걸리므로 이 스레드는 자신이 소유하던 mutex를 잊는다 */
            runner_thread.owned = NULL;
            runner_thread.mutexes--;
        }
        for (i = 0; i < 20000u && GET(wgot) == -99; i++)    /* it may hang in the freed memory / 해제된 메모리에서 멈출 수 있다 */
            usleep(50);
        given_up += GET(wgot) == KW_ETIMEOUT;
        for (i = 0; i < sizeof(wblk) / sizeof(uint32_t); i++)
            changed += ((const uint32_t *)(const void *)&wblk)[i] != 0x5A5A5A5Au;
        if (changed)                    /* the waiter may hang in there with the kernel lock: no call returns
                                         * 대기자가 커널 잠금을 잡은 채 그 안에서 멈추면 어떤 호출도 복귀하지 않는다 */
            break;
        join(0);
    }
    CHECK(changed == 0);
    if (changed)
        exit(1);
    CHECK(given_up == round);
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
}

/* A waiter that gets what it waits for leaves no trace in the count of the waiters.
 * 기다리던 것을 받은 대기자는 대기자 수에 남지 않는다. */
static void test_waiter_count(void)
{
    static const uint8_t kinds[] = { W_GIVEN, W_MUTEX, W_RWLOCK, W_PIPE };
    uint32_t i;

    for (i = 0; i < sizeof(kinds); i++) {
        const uintptr_t kind = kinds[i];
        const uint32_t *nwait = kind == W_GIVEN ? &wblk.sem.nwait : kind == W_MUTEX ? &wblk.m.nwait :
                                kind == W_RWLOCK ? &wblk.rw.nwait : &wblk.pipe.nwait;

        PUT(wgot, -99);
        wblk_init(kind);
        start(0, wforeign, (void *)kind, 9, KW_AFFINITY_ANY);
        AWAIT(kw_thread_state(&th[0]) == KW_THREAD_BLOCKED && GET(*nwait) == 1u);
        if (kind == W_GIVEN)
            CHECK(kw_sem_give(&wblk.sem) == KW_OK);
        if (kind == W_PIPE)
            CHECK(kw_pipe_write(&wblk.pipe, "x", 1, KW_NO_WAIT) == 1);
        wblk_let_go(kind);
        join(0);
        CHECK(GET(wgot) == (kind == W_PIPE ? 1 : KW_OK) && GET(*nwait) == 0u);
        CHECK(kind != W_MUTEX || wblk.m.owner == &th[0]);
        CHECK(kind != W_RWLOCK || wblk.rw.writer == &th[0]);
    }
}

/* ---- the list of threads -----------------------------------------------
 * 스레드 목록 */
static void test_thread_list(void)
{
    static char name[24] = "a-name-of-20-letters";
    kw_thread_info_t info[8];
    kw_core_info_t ci;
    uint32_t n, i, found = 0, unnamed = 0;

    CHECK(kw_thread_create(&th[2], name, sleeper, NULL, stacks[2], sizeof(stacks[2]), 9, KW_AFFINITY_ANY) == KW_OK);
    CHECK(kw_thread_create(&th[3], NULL, sleeper, NULL, stacks[3], sizeof(stacks[3]), 9, KW_AFFINITY_ANY) == KW_OK);
    AWAIT(kw_thread_state(&th[2]) == KW_THREAD_SLEEPING && kw_thread_state(&th[3]) == KW_THREAD_SLEEPING);
    n = kw_thread_list(info, 8);
    CHECK(n == 4u);                                         /* with this thread and the system work queue
                                                             * 이 스레드와 시스템 작업 큐 포함 */
    name[0] = 'X';
    for (i = 0; i < n; i++) {
        if (info[i].thread == &th[2]) {
            CHECK(strcmp(info[i].name, "a-name-of-20-le") == 0);
            CHECK(info[i].stack_unused == kw_thread_stack_unused(&th[2]));  /* found in many slices / 여러 구간으로 나눠 찾았다 */
            found++;
        }
        unnamed += info[i].thread == &th[3] && strcmp(info[i].name, "") == 0;
    }
    CHECK(found == 1u && unnamed == 1u);
    CHECK(kw_thread_list(info, 1) == 1u);
    /* a stack that is used up to its end
     * 끝까지 사용한 스택 */
    stacks[2][1] = 0;
    CHECK(kw_thread_list(info, 8) == n && kw_thread_stack_unused(&th[2]) == 0u);
    for (i = 0; i < n; i++)
        CHECK(info[i].thread != &th[2] || info[i].stack_unused == 0u);
    CHECK(kw_thread_abort(&th[2]) == KW_OK && kw_thread_abort(&th[3]) == KW_OK);
    join(2);
    join(3);
    kw_sched_lock();
    CHECK(kw_core_get_info(kw_core_id(), &ci) == KW_OK && strcmp(ci.current_name, "runner") == 0);
    kw_sched_unlock();
}

static volatile uint32_t churn_stop, churned;

/* Threads that end all the time, and whose memory is gone at once, name included.
 * 계속 종료되며 이름을 포함한 메모리가 즉시 해제되는 스레드들. */
static void churn(void *arg)
{
    struct block { kw_thread_t t; char name[16]; uint32_t stack[1024]; } *b;

    (void)arg;
    while (!GET(churn_stop)) {
        b = (struct block *)malloc(sizeof(*b));
        strcpy(b->name, "short-lived");
        if (kw_thread_create(&b->t, b->name, nop_cb, NULL, b->stack, sizeof(b->stack), 9, KW_AFFINITY_ANY) != KW_OK)
            break;
        (void)kw_thread_join(&b->t, KW_FOREVER);
        memset(b, 0x5A, sizeof(*b));    /* somebody else uses the memory for a while / 다른 쪽이 잠시 메모리를 쓴다 */
        usleep(100);
        free(b);
        COUNT(churned);
    }
}

static void test_thread_list_ends(void)
{
    kw_thread_info_t info[8];
    uint32_t round, i, n, bad = 0, met = 0;

    PUT(churn_stop, 0);
    PUT(churned, 0);
    for (i = 1; i < 4u; i++)            /* their stacks are searched first: time for the others to end
                                         * 이 스택들부터 찾아 다른 스레드가 끝날 시간을 준다 */
        start((int)i, sleeper, NULL, 9, KW_AFFINITY_ANY);
    start(0, churn, NULL, 10, KW_AFFINITY_ANY);
    AWAIT(GET(churned) > 3u);
    for (round = 0; round < 20000000u && GET(churned) < 500u && bad < 3u; round++) {
        n = kw_thread_list(info, 8);
        for (i = 0; i < n; i++) {
            if (strcmp(info[i].name, "runner") == 0 || strcmp(info[i].name, "sysworkq") == 0 ||
                strcmp(info[i].name, "t") == 0)
                continue;
            met++;
            bad += strcmp(info[i].name, "short-lived") != 0 || info[i].stack_unused >= info[i].stack_size;
        }
        if (NCORES == 1)
            kw_thread_yield();
    }
    CHECK(bad == 0 && (NCORES == 1 || met > 0));
    PUT(churn_stop, 1);
    join(0);
    for (i = 1; i < 4u; i++) {
        CHECK(kw_thread_abort(&th[i]) == KW_OK);
        join((int)i);
    }
}

void kw_test_area_init(void) { CHECK(kw_sys_workq_start() == KW_OK); }

KW_TESTS_BEGIN
    KW_TEST(test_module_range)
    KW_TEST(test_range_borders)
    KW_TEST(test_work_handed)
    KW_TEST(test_mutex_count)
    KW_TEST(test_scan_mutex_holder)
    KW_TEST(test_scan_spared)
    KW_TEST(test_scan_hot_mutex)
    KW_TEST(test_two_callbacks)
    KW_TEST(test_purge_reused_timer)
    KW_TEST(test_purge_reused_work)
    KW_TEST(test_timer_status)
    KW_TEST(test_scan_woken)
    KW_TEST(test_scan_give_up)
    KW_TEST(test_waiter_count)
    KW_TEST(test_thread_list)
    KW_TEST(test_thread_list_ends)
KW_TESTS_END

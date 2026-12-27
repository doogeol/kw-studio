/* What the wait and wake paths of the kernel promise when two cores meet in them, one test for each promise:
 *
 *   test_abort_entering_wait   an abort is not undone by a wait that its victim begins at the same moment
 *   test_time_monotonic        time does not go back when timer callbacks and kw_tick_advance() overlap
 *   test_block_masked          a call that cannot block says so at once and changes nothing
 *   test_poll_race             kw_poll() does not sleep through a message that is being stored
 *   test_lifetime_*,           an object may be destroyed as soon as the wait on it has returned
 *   test_flush_lifetime
 *   test_sem_give_full         a semaphore with blocked takers is not full
 *   test_late_ipi              a core that blocks switches although the interrupt of another core is still on its way
 *   test_start_order           no core schedules a thread before core 0 is online
 *   test_boost_of_ended        a waiter that is ended between the end of its time limit and its next run lends no priority
 *   test_cond_announced        who releases the mutex in kw_cond_wait() counts as a waiter before anybody else can have it
 *   test_dwork_at_once         delayed work that is wanted at once runs once, not again at the end of the old delay
 *   test_mutex_storm           a mutex under every kind of call at once has one owner and is as new afterwards
 *
 * Most of them need a second core and do nothing with one. A test stops after a few bad rounds, so that a kernel
 * with a defect fails and does not only run into the time limit. No good result depends on the speed of the host:
 * where a test waits for something that must happen, it waits without a limit of its own or for many seconds.
 * 커널의 대기와 깨우기 경로에서 두 코어가 만날 때 보장해야 할 동작을 하나씩 시험한다. test_abort_entering_wait는 중단 대상이
 * 동시에 대기를 시작해도 중단이 취소되지 않는지 확인한다. test_time_monotonic은 타이머 콜백과 kw_tick_advance()가 겹쳐도
 * 시간이 거꾸로 가지 않는지 본다. test_block_masked는 블로킹할 수 없는 호출이 즉시 이를 알리고 아무것도 바꾸지 않는지
 * 확인한다. test_poll_race는 kw_poll()이 저장 중인 메시지를 놓치고 잠들지 않는지 본다. test_lifetime_*와 test_flush_lifetime은
 * 대기에서 복귀하자마자 객체를 없앨 수 있는지 본다. test_sem_give_full은 받으려는 대기자가 있는 세마포어를 가득 찬 것으로 보지
 * 않는지 확인한다. test_late_ipi는 다른 코어의 인터럽트가 도착하기 전에도 블로킹하는 코어가 전환하는지 본다.
 * test_start_order는 코어 0이 동작하기 전에 다른 코어가 스레드를 스케줄하지 않는지 확인한다. test_boost_of_ended는 시간 만료
 * 후 다시 실행되기 전에 종료된 대기자가 우선순위를 빌려주지 않는지 본다. test_cond_announced는 kw_cond_wait()에서 mutex를 놓은
 * 쪽을 다른 쪽이 mutex를 얻기 전에 대기자로 세는지 확인한다. test_dwork_at_once는 즉시 실행을 요청한 지연 작업이 한 번만
 * 실행되고 원래 지연이 끝날 때 반복되지 않는지 본다. test_mutex_storm은 모든 종류의 호출이 몰려도 mutex 소유자가 하나이고 이후
 * 초기 상태로 돌아오는지 확인한다. 대부분은 코어가 두 개 이상 필요해 단일 코어에서 동작하지 않는다. 몇 회 실패하면 테스트를
 * 멈춰 커널 결함이 전체 시간 초과 대신 검사 실패로 드러나게 한다. 호스트 속도가 성공 여부에 영향을 주지 않도록 반드시 일어나야
 * 하는 일은 자체 시간 제한 없이 또는 여러 초 동안 기다린다. */
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include "kw_test.h"
#include "kw_internal.h"
#include <kw/kw_work.h>

#define NC KW_CFG_NUM_CORES
#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)
#define BAD_ENOUGH 3u           /* bad rounds after which a test gives up / 테스트를 포기하기까지의 실패 횟수 */

/* One check for a whole race test: the number of rounds that run depends on the machine.
 * 장비에 따라 반복 횟수가 달라지므로 경쟁 테스트 전체에 대해 한 번 검사한다. */
static void report(const char *what, uint32_t bad, uint32_t rounds)
{
    if (bad)
        printf("  %s: %u bad of %u\n", what, (unsigned)bad, (unsigned)rounds);
    CHECK(bad == 0);
}

static kw_thread_t th[4];
static uint32_t st[4][2048];

static void start(int i, void (*fn)(void *), void *arg, uint8_t prio, uint32_t affinity)
{
    CHECK(kw_thread_create(&th[i], "regress", fn, arg, st[i], sizeof(st[i]), prio, affinity) == KW_OK);
}

static void end(int i)
{
    (void)kw_thread_abort(&th[i]);
    CHECK(kw_thread_join(&th[i], KW_FOREVER) == KW_OK);
}

/* ---- abort against the start of a wait ---------------------------------
 * 대기 시작과 중단의 경합 */
/* The runner holds the kernel lock until the victim, on its way into a wait, and the aborter both spin on it.
 * Who gets it first is up to the host; both orders come up.
 * 테스트 실행 스레드는 대기에 진입하는 대상과 이를 중단할 스레드가 모두 커널 잠금을 기다리며 돌 때까지 그 잠금을 잡는다. 어느
 * 쪽이 먼저 얻는지는 호스트가 결정해 두 순서가 모두 나타난다. */
static volatile int a_go, a_done;
static kw_sem_t a_sem;

static void abort_victim(void *arg)
{
    kw_poll_event_t ev;

    while (!GET(a_go))
        sched_yield();
    switch ((uintptr_t)arg) {
    case 0:
        (void)kw_thread_sleep(3);
        break;
    case 1:
        (void)kw_sem_take(&a_sem, 30);
        break;
    default:
        kw_poll_event_init(&ev, KW_POLL_SEM, &a_sem, 0);
        (void)kw_poll(&ev, 1, 30);
        break;
    }
    for (;;)                            /* only a victim that survived gets here / 중단되지 않은 대상만 여기까지 온다 */
        (void)kw_thread_sleep(100000);
}

static void aborter(void *arg)
{
    (void)arg;
    while (!GET(a_go))
        sched_yield();
    (void)kw_thread_abort(&th[1]);
    PUT(a_done, 1);
}

static void test_abort_entering_wait(void)
{
    uint32_t round, bad = 0;

    if (NC < 3)                         /* the runner, the victim and the aborter each occupy a core
                                         * 실행 스레드, 중단 대상, 중단하는 쪽이 각각 코어 하나를 차지한다 */
        return;
    for (round = 0; round < 90u && bad < BAD_ENOUGH; round++) {
        kw_key_t key;

        kw_sem_init(&a_sem, 0, 1);
        PUT(a_go, 0);
        PUT(a_done, 0);
        start(1, abort_victim, (void *)(uintptr_t)(round % 3u), 5, KW_AFFINITY_ANY);
        start(2, aborter, NULL, 5, KW_AFFINITY_ANY);
        (void)kw_thread_sleep(5);
        key = kw_lock();
        PUT(a_go, 1);
        usleep(2000);
        kw_unlock(key);
        CHECK(kw_thread_join(&th[2], KW_FOREVER) == KW_OK);
        (void)kw_thread_sleep(60);      /* longer than any wait of the victim / 대상 스레드의 어떤 대기보다도 길다 */
        key = kw_lock();
        /* dead for good, and nothing of it is left at the semaphore
         * 완전히 종료됐고 세마포어에도 흔적이 없다 */
        if (!GET(a_done) || th[1].state != KW_ST_DEAD || a_sem.nwait ||
            !kw_list_empty(&a_sem.waitq) || !kw_list_empty(&a_sem.pollq))
            bad++;
        kw_unlock(key);
        end(1);
    }
    report("abort against the start of a wait", bad, round);
}

/* ---- time while a timer callback runs ----------------------------------
 * 타이머 콜백 실행 중의 시간 */
#if !KW_CFG_TICKLESS
static volatile int cb_started, cb_release, cb_done;

static void slow_callback(void *arg)
{
    (void)arg;
    PUT(cb_started, 1);
    while (!GET(cb_release))
        usleep(100);
    PUT(cb_done, 1);
}

static void test_time_monotonic(void)
{
    kw_timer_t tm;
    kw_tick_t before, after;

    if (NC < 2)
        return;
    (void)kw_thread_migrate(NULL, KW_CFG_TICK_CORE ? 0 : 1);    /* the callback occupies the tick core
                                                                 * 콜백이 틱 코어를 점유한다 */
    kw_timer_init(&tm, slow_callback, NULL);
    (void)kw_timer_start(&tm, 2, 0);
    while (!GET(cb_started))
        sched_yield();
    kw_tick_advance(1000);
    before = kw_tick_get();
    PUT(cb_release, 1);
    while (!GET(cb_done))
        sched_yield();
    usleep(3000);
    after = kw_tick_get();
    (void)kw_thread_set_affinity(NULL, KW_AFFINITY_ANY);
    report("time goes back", after < before, 1);
}
#endif

/* ---- blocking calls where blocking is not allowed ----------------------
 * 블로킹이 허용되지 않는 곳에서의 블로킹 호출 */
#define MASKED_WAIT 5000u       /* ticks: a call that does wait is seen by the time it takes
                                 * 틱 단위다. 실제로 기다리는 호출은 소요 시간으로 알 수 있다 */
static kw_mutex_t c_mutex;
static kw_rwlock_t c_rwlock;
static volatile int c_hold;

static void c_holder(void *arg)
{
    (void)arg;
    (void)kw_mutex_lock(&c_mutex, KW_FOREVER);
    (void)kw_rwlock_write_lock(&c_rwlock, KW_FOREVER);
    PUT(c_hold, 1);
    while (GET(c_hold))
        (void)kw_thread_sleep(1);
    (void)kw_rwlock_unlock(&c_rwlock);
    (void)kw_mutex_unlock(&c_mutex);
}

/* Waits for the mutex that the test holds: it gets it at once if a call lets go of it.
 * 테스트가 잡은 mutex를 기다린다. 어떤 호출이 mutex를 놓으면 즉시 얻는다. */
static void c_contender(void *arg)
{
    (void)kw_mutex_lock((kw_mutex_t *)arg, KW_FOREVER);
    (void)kw_mutex_unlock((kw_mutex_t *)arg);
}

/* Has the call left the running thread behind as blocked? Then it is taken back, and the test goes on.
 * 호출 후 실행 중인 스레드가 블로킹 상태로 남았다면 원상 복구한 뒤 테스트를 계속한다. */
static int left_blocked(void)
{
    kw_key_t key = kw_lock();
    kw_thread_t *cur = kw_current();
    int blocked = cur->state != KW_ST_RUNNING;

    if (cur->state == KW_ST_BLOCKED)
        kw_unblock(cur, KW_EISR);
    kw_unlock(key);
    return blocked;
}

static uint32_t c_calls, c_bad;

static void masked_call(int good, const char *text, uint32_t round)
{
    int blocked = left_blocked();

    c_calls++;
    if (good && !blocked)
        return;
    c_bad++;
    printf("  %s with %s%s\n", text, round ? "a spinlock held" : "interrupts masked", blocked ? ": left blocked" : "");
    fflush(stdout);                     /* a later call may not come back / 이후 호출이 복귀하지 않을 수 있다 */
}
#define MASKED(expr) masked_call((expr), #expr, round)

static void test_block_masked(void)
{
    static uint32_t heap_mem[64 + KW_HEAP_OVERHEAD / 4], pipe_buf[2][4], q_buf[2][4];
    static uintptr_t stack_buf[2];
    static kw_spinlock_t spin;
    uint32_t round, v = 0, key;
    uintptr_t up;
    kw_tick_t begin;
    kw_sem_t sem;
    kw_mutex_t mutex;
    kw_cond_t cond;
    kw_evt_t evt;
    kw_msgq_t empty_q, full_q;
    kw_queue_t queue;
    kw_stack_t stack;
    kw_pipe_t empty_pipe, full_pipe;
    kw_mbox_t mbox;
    kw_mbox_msg_t msg;
    kw_heap_t heap;
    kw_timer_t timer;
    kw_poll_event_t ev;

    kw_sem_init(&sem, 0, 1);
    kw_mutex_init(&mutex);
    kw_cond_init(&cond);
    kw_evt_init(&evt);
    kw_msgq_init(&empty_q, q_buf[0], 4, 1);
    kw_msgq_init(&full_q, q_buf[1], 4, 1);
    kw_queue_init(&queue);
    kw_stack_init(&stack, stack_buf, 2);
    kw_pipe_init(&empty_pipe, pipe_buf[0], 16);
    kw_pipe_init(&full_pipe, pipe_buf[1], 16);
    kw_mbox_init(&mbox);
    memset(&msg, 0, sizeof(msg));
    CHECK(kw_heap_init(&heap, heap_mem, sizeof(heap_mem)) == KW_OK);
    kw_timer_init(&timer, NULL, NULL);
    kw_poll_event_init(&ev, KW_POLL_SEM, &sem, 0);
    kw_mutex_init(&c_mutex);
    kw_rwlock_init(&c_rwlock);
    start(1, c_holder, NULL, 5, KW_AFFINITY_ANY);
    while (!GET(c_hold))
        (void)kw_thread_sleep(1);
    CHECK(kw_msgq_send(&full_q, &v, KW_NO_WAIT) == KW_OK);
    CHECK(kw_pipe_write(&full_pipe, heap_mem, 16, KW_NO_WAIT) == 16);
    CHECK(kw_mutex_lock(&mutex, KW_FOREVER) == KW_OK && kw_mutex_lock(&mutex, KW_FOREVER) == KW_OK);
    start(2, c_contender, &mutex, 5, KW_AFFINITY_ANY);
    while (th[2].state != KW_ST_BLOCKED)
        (void)kw_thread_sleep(1);

    c_calls = c_bad = 0;
    for (round = 0; round < 2; round++) {
        (void)kw_timer_start(&timer, 1000000, 0);
        begin = kw_tick_get();
        key = round ? kw_spin_lock(&spin) : kw_irq_lock();
        MASKED(kw_sem_take(&sem, MASKED_WAIT) == KW_EISR);
        MASKED(kw_mutex_lock(&c_mutex, MASKED_WAIT) == KW_EISR);
        MASKED(kw_rwlock_read_lock(&c_rwlock, MASKED_WAIT) == KW_EISR);
        MASKED(kw_rwlock_write_lock(&c_rwlock, MASKED_WAIT) == KW_EISR);
        MASKED(kw_cond_wait(&cond, &mutex, MASKED_WAIT) == KW_EISR);
        MASKED(mutex.owner == kw_current() && mutex.nest == 2u);        /* neither released nor half released
             * 완전히 풀리지도 일부만 풀리지도 않았다 */
        MASKED(kw_evt_wait(&evt, 1, 0, MASKED_WAIT, NULL) == KW_EISR);
        MASKED(kw_msgq_recv(&empty_q, &v, MASKED_WAIT) == KW_EISR);
        MASKED(kw_msgq_send(&full_q, &v, MASKED_WAIT) == KW_EISR);
        MASKED(kw_queue_get(&queue, MASKED_WAIT) == NULL);
        MASKED(kw_stack_pop(&stack, &up, MASKED_WAIT) == KW_EISR);
        MASKED(kw_pipe_read(&empty_pipe, &v, 4, MASKED_WAIT) == KW_ETIMEOUT);
        MASKED(kw_pipe_write(&full_pipe, &v, 4, MASKED_WAIT) == KW_ETIMEOUT);
        MASKED(kw_mbox_put(&mbox, &msg, MASKED_WAIT) == KW_EISR);
        MASKED(kw_mbox_get(&mbox, &msg, MASKED_WAIT) == KW_EISR);
        MASKED(kw_poll(&ev, 1, MASKED_WAIT) == KW_EISR);
        MASKED(kw_heap_alloc(&heap, 4096, MASKED_WAIT) == NULL);
        MASKED(kw_timer_status_sync(&timer) == 0);
        MASKED(kw_thread_sleep(MASKED_WAIT) == KW_EISR);
        MASKED(kw_thread_sleep_until(kw_tick_get() + MASKED_WAIT) == KW_EISR);
        MASKED(kw_thread_notify_wait(1, MASKED_WAIT, NULL) == KW_EISR);
        MASKED(kw_thread_join(&th[1], MASKED_WAIT) == KW_EISR);
        MASKED(kw_workq_flush(&kw_sys_workq, MASKED_WAIT) == KW_EISR);
        if (round)
            kw_spin_unlock(&spin, key);
        else
            kw_irq_unlock(key);
        MASKED(kw_tick_get() - begin < MASKED_WAIT / 2u);
        MASKED(!sem.nwait && !cond.nwait && !evt.nwait && !empty_q.nwait && !full_q.nwait && !queue.nwait);
        MASKED(!stack.nwait && !empty_pipe.nwait && !full_pipe.nwait && !heap.nwait);
        MASKED(!c_mutex.nwait && !c_rwlock.nwait);
        MASKED(kw_list_empty(&sem.waitq) && kw_list_empty(&sem.pollq) && kw_list_empty(&cond.waitq));
        MASKED(kw_list_empty(&empty_q.rq) && kw_list_empty(&full_q.sq) && kw_list_empty(&timer.waitq));
        MASKED(kw_list_empty(&empty_pipe.rq) && kw_list_empty(&full_pipe.wq) && kw_list_empty(&heap.waitq));
        MASKED(kw_list_empty(&mbox.txq) && kw_list_empty(&mbox.rxq) && kw_list_empty(&th[1].joinq));
    }
    (void)kw_timer_stop(&timer);
    /* and afterwards everything works as before
     * 이후에도 모두 이전처럼 동작한다 */
    round = 0;
    MASKED(kw_mutex_unlock(&mutex) == KW_OK && kw_mutex_unlock(&mutex) == KW_OK);
    CHECK(kw_thread_join(&th[2], KW_FOREVER) == KW_OK);
    MASKED(!mutex.owner && !mutex.nwait);
    MASKED(kw_sem_take(&sem, 3) == KW_ETIMEOUT);
    PUT(c_hold, 0);
    CHECK(kw_thread_join(&th[1], KW_FOREVER) == KW_OK);
    MASKED(kw_mutex_lock(&c_mutex, KW_NO_WAIT) == KW_OK && kw_mutex_unlock(&c_mutex) == KW_OK);
    report("blocking calls where blocking is not allowed", c_bad, c_calls);
}

/* ---- poll against a sender in its fast path ----------------------------
 * poll과 송신자의 빠른 경로 간 경합 */
/* The item is so large that the copy into the queue takes most of a millisecond: kw_poll() begins inside it.
 * 항목이 커서 큐에 복사하는 데 거의 1밀리초가 걸린다. 그동안 kw_poll()이 시작된다. */
#define ITEM (8u << 20)
#define POLL_WAIT 2000u         /* ticks: much longer than the copy, also on a busy host
                                 * 틱 단위다. 바쁜 호스트에서도 복사 시간보다 훨씬 길다 */
static kw_msgq_t d_queue;
static uint8_t *d_src, *d_dst;
static kw_sem_t d_go;
static volatile int d_state;

static void d_sender(void *arg)
{
    (void)arg;
    for (;;) {
        (void)kw_sem_take(&d_go, KW_FOREVER);
        PUT(d_state, 1);
        (void)kw_msgq_send(&d_queue, d_src, KW_NO_WAIT);
        PUT(d_state, 2);
    }
}

static void test_poll_race(void)
{
    kw_poll_event_t ev;
    uint32_t round, bad = 0;
    uint8_t *buf;

    if (NC < 2)
        return;
    buf = malloc(ITEM);
    d_src = malloc(ITEM);
    d_dst = malloc(ITEM);
    CHECK(buf && d_src && d_dst);
    if (!buf || !d_src || !d_dst)
        return;
    memset(buf, 0, ITEM);               /* every page is there before the copies are timed
                                         * 복사 시간을 재기 전에 모든 페이지를 준비한다 */
    memset(d_src, 1, ITEM);
    memset(d_dst, 0, ITEM);
    kw_msgq_init(&d_queue, buf, ITEM, 1);
    kw_sem_init(&d_go, 0, 1);
    kw_poll_event_init(&ev, KW_POLL_MSGQ, &d_queue, 0);
    (void)kw_thread_migrate(NULL, 0);
    start(1, d_sender, NULL, 10, KW_CORE(1));
    for (round = 0; round < 40u && bad < BAD_ENOUGH; round++) {
        int r;

        PUT(d_state, 0);
        (void)kw_sem_give(&d_go);
        while (GET(d_state) == 0) { }
        usleep(20);
        kw_thread_self()->wait_result = KW_OK;
        r = kw_poll(&ev, 1, POLL_WAIT);
        /* Ready only because the time was up: it has slept while the message was there.
         * 시간 만료로만 준비 상태가 됐다면 메시지가 있는데도 잠들어 있었다는 뜻이다. */
        if (r != KW_OK || kw_thread_self()->wait_result == KW_ETIMEOUT)
            bad++;
        while (GET(d_state) != 2) { }
        (void)kw_msgq_recv(&d_queue, d_dst, KW_NO_WAIT);
    }
    (void)kw_thread_set_affinity(NULL, KW_AFFINITY_ANY);
    end(1);
    free(buf);
    free(d_src);
    free(d_dst);
    report("poll against a sender", bad, round);
}

/* ---- the object after the wait has returned ----------------------------
 * 대기가 복귀한 뒤의 객체 */
/* As soon as the wait has returned the object is overwritten with values that a late giver would act on: a
 * waiter count that is not 0, a wait queue with a thread in it. Then nothing of it may change any more.
 * 대기에서 복귀하자마자 늦게 도착한 제공자가 반응할 값으로 객체를 덮어쓴다. 대기자 수를 0이 아니게 하고 대기 큐에 스레드를
 * 넣는다. 이후에는 아무것도 바뀌면 안 된다. */
#define LIFE_ROUNDS 20000u      /* or ... / 또는 */
#define LIFE_US     5000000u    /* ... this long, whichever ends first / 이 시간까지 중 먼저 끝나는 쪽 */
enum { LIFE_SEM, LIFE_EVT, LIFE_QUEUE, LIFE_STACK, LIFE_MSGQ };
static union {
    kw_sem_t sem;
    kw_evt_t evt;
    kw_queue_t queue;
    kw_stack_t stack;
    kw_msgq_t msgq;
} obj;
static volatile uint32_t e_go, e_given;
static int e_kind;
static void *e_item[2];
static uintptr_t e_stack_buf[2];
static uint32_t e_msgq_buf[2];

static void e_giver(void *arg)
{
    uint32_t last = 0, now, v = 7;

    (void)arg;
    for (;;) {
        while ((now = GET(e_go)) == last) { }
        if (now == 0xFFFFFFFFu)
            return;                     /* the simulation cannot abort a thread that spins without a call
                                         * 시뮬레이션은 호출 없이 계속 도는 스레드를 중단할 수 없다 */
        last = now;
        switch (e_kind) {
        case LIFE_SEM:
            (void)kw_sem_give(&obj.sem);
            break;
        case LIFE_EVT:
            (void)kw_evt_set(&obj.evt, 1u);
            break;
        case LIFE_QUEUE:
            kw_queue_append(&obj.queue, e_item);
            break;
        case LIFE_STACK:
            (void)kw_stack_push(&obj.stack, 7u);
            break;
        default:
            (void)kw_msgq_send(&obj.msgq, &v, KW_NO_WAIT);
            break;
        }
        PUT(e_given, now);
    }
}

/* A new object of the kind under test.
 * 시험할 종류의 새 객체. */
static void life_begin(void)
{
    memset(&obj, 0, sizeof(obj));
    switch (e_kind) {
    case LIFE_SEM:
        kw_sem_init(&obj.sem, 0, 1);
        break;
    case LIFE_EVT:
        kw_evt_init(&obj.evt);
        break;
    case LIFE_QUEUE:
        kw_queue_init(&obj.queue);
        break;
    case LIFE_STACK:
        kw_stack_init(&obj.stack, e_stack_buf, 2);
        break;
    default:
        kw_msgq_init(&obj.msgq, e_msgq_buf, 4, 2);
        break;
    }
}

static int life_wait(uint32_t timeout)
{
    uint32_t v;
    uintptr_t up;

    switch (e_kind) {
    case LIFE_SEM:
        return kw_sem_take(&obj.sem, timeout);
    case LIFE_EVT:
        return kw_evt_wait(&obj.evt, 1u, KW_EVT_CLEAR, timeout, NULL);
    case LIFE_QUEUE:
        return kw_queue_get(&obj.queue, timeout) ? KW_OK : KW_EAGAIN;
    case LIFE_STACK:
        return kw_stack_pop(&obj.stack, &up, timeout);
    default:
        return kw_msgq_recv(&obj.msgq, &v, timeout);
    }
}

static uint32_t *life_nwait(void)
{
    switch (e_kind) {
    case LIFE_SEM:
        return &obj.sem.nwait;
    case LIFE_EVT:
        return &obj.evt.nwait;
    case LIFE_QUEUE:
        return &obj.queue.nwait;
    case LIFE_STACK:
        return &obj.stack.nwait;
    default:
        return &obj.msgq.nwait;
    }
}

/* The giver sees a waiter, but by the time it has the kernel lock the waiter has given up: what it does then for
 * nobody is seen by a later call of the former waiter that never blocks. The runner plays the waiter's part.
 * 제공자가 대기자를 확인했지만 커널 잠금을 잡을 때는 대기자가 이미 포기했다. 이때 받을 사람 없이 처리한 결과를 이전 대기자가
 * 나중에 블로킹 없는 호출로 확인한다. 테스트 실행 스레드가 대기자 역할을 한다. */
static int life_wait_again(uint32_t round)
{
    kw_key_t key = kw_lock();
    volatile uint32_t spin;
    int r;

    kw_nwait_inc(life_nwait());
    PUT(e_go, round);
    for (spin = 400u + round % 64u; spin; spin--) { }           /* the giver is on its way to the kernel lock
                                                                 * 제공자가 커널 잠금을 잡으러 가는 중이다 */
    kw_nwait_dec(life_nwait());
    kw_unlock(key);
    while ((r = life_wait(KW_NO_WAIT)) == KW_EAGAIN) { }
    return r;
}

/* The object is the caller's again and becomes something else, well-formed for a late giver.
 * 객체는 다시 호출자 소유가 되며 늦은 제공자가 보기에 형식이 올바른 다른 객체로 바뀐다. */
static void life_end(kw_thread_t *fake)
{
    switch (e_kind) {
    case LIFE_SEM:
        obj.sem.count = 5;
        obj.sem.max = 9;
        obj.sem.nwait = 1;
        obj.sem.waitq.next = obj.sem.waitq.prev = &fake->node;
        break;
    case LIFE_EVT:
        obj.evt.bits = 8;
        obj.evt.nwait = 1;
        obj.evt.waitq.next = obj.evt.waitq.prev = &fake->node;
        break;
    case LIFE_QUEUE:
        obj.queue.nwait = 3;
        break;
    case LIFE_STACK:
        obj.stack.nwait = 3;
        break;
    default:
        obj.msgq.nwait = 3;
        break;
    }
}

static void life_rounds(int kind, int again, const char *what)
{
    static kw_thread_t fake;            /* what a late giver finds in the wait queue / 늦은 제공자가 대기 큐에서 발견하는 내용 */
    uint32_t round, bad = 0;
    uint64_t limit = kw_arch_time_us() + LIFE_US;
    volatile uint32_t spin;

    if (NC < 2)
        return;
    e_kind = kind;
    PUT(e_go, 0);
    PUT(e_given, 0);
    (void)kw_thread_migrate(NULL, 0);
    start(1, e_giver, NULL, 10, KW_CORE(1));
    for (round = 1; round <= LIFE_ROUNDS && bad < BAD_ENOUGH && (round % 256u || kw_arch_time_us() < limit); round++) {
        unsigned char copy[sizeof(obj)];
        int r;

        life_begin();
        memset(&fake, 0, sizeof(fake));
        kw_list_init(&fake.node);
        kw_list_init(&fake.timeout.node);
        fake.state = KW_THREAD_BLOCKED;
        fake.suspend_req = 1;           /* waking it only parks it / 깨워도 일시 중지 상태가 될 뿐이다 */
        fake.cpu = KW_CPU_NONE;
        fake.wait_result = -99;
        fake.wait_bits = 1u;
        if (again) {
            r = life_wait_again(round);
        } else {
            PUT(e_go, round);
            for (spin = round % 64u; spin; spin--) { }
            r = life_wait(KW_FOREVER);
        }
        life_end(&fake);
        memcpy(copy, &obj, sizeof(obj));
        while (GET(e_given) != round) { }
        if (r != KW_OK || memcmp(copy, &obj, sizeof(obj)) || fake.wait_result != -99 ||
            fake.state != KW_THREAD_BLOCKED)
            bad++;
    }
    PUT(e_go, 0xFFFFFFFFu);
    CHECK(kw_thread_join(&th[1], KW_FOREVER) == KW_OK);
    (void)kw_thread_set_affinity(NULL, KW_AFFINITY_ANY);
    if (bad)
        printf("  %s:\n", again ? "after a wait that was given up" : "after the wait");
    report(what, bad, round - 1u);
}

static void lifetime(int kind, const char *what)
{
    life_rounds(kind, 0, what);
    life_rounds(kind, 1, what);
}

static void test_lifetime_sem(void) { lifetime(LIFE_SEM, "semaphore touched after its return"); }
static void test_lifetime_evt(void) { lifetime(LIFE_EVT, "event flags touched after its return"); }
static void test_lifetime_queue(void) { lifetime(LIFE_QUEUE, "queue touched after its return"); }
static void test_lifetime_stack(void) { lifetime(LIFE_STACK, "stack touched after its return"); }
static void test_lifetime_msgq(void) { lifetime(LIFE_MSGQ, "message queue touched after its return"); }

/* kw_workq_flush() waits on a semaphore in its own frame: the next function that its caller calls uses that memory
 * again at once. The pattern is what a late kw_sem_give() would take for a waiter count and a wait queue.
 * kw_workq_flush()는 자기 스택 프레임의 세마포어에서 기다린다. 호출자가 다음에 호출하는 함수가 그 메모리를 즉시 재사용한다.
 * 패턴은 뒤늦은 kw_sem_give()가 대기자 수와 대기 큐로 인식할 값이다. */
static volatile uint32_t w_running;

static void short_work(kw_work_t *w)
{
    volatile uint32_t spin;

    (void)w;
    PUT(w_running, 1);
    for (spin = GET(e_given) % 64u; spin; spin--) { }
}

static __attribute__((noinline)) uint32_t use_frame(void)
{
    volatile uint32_t frame[96];
    uint32_t i, changed = 0;

    for (i = 0; i < 96u; i++)
        frame[i] = 0x5A5A5A5Au;
    for (i = 0; i < 96u; i++)
        changed |= frame[i] != 0x5A5A5A5Au;
    return changed;
}

static void test_flush_lifetime(void)
{
    static kw_work_t w;
    uint32_t round, bad = 0;
    uint64_t limit = kw_arch_time_us() + LIFE_US;

    kw_work_init(&w, short_work);
    for (round = 0; round < LIFE_ROUNDS && bad < BAD_ENOUGH && kw_arch_time_us() < limit; round++) {
        int r;

        PUT(w_running, 0);
        PUT(e_given, round);            /* length of the handler: the give comes at another moment of the take
                                         * 핸들러 길이를 바꿔 take 중 다른 시점에 give가 오게 한다 */
        (void)kw_work_submit(&kw_sys_workq, &w);
        while (NC > 1 && !GET(w_running)) { }
        r = kw_workq_flush(&kw_sys_workq, KW_FOREVER);
        if (use_frame() || r != KW_OK)
            bad++;
    }
    report("stack frame touched after kw_workq_flush()", bad, round);
}

/* ---- two gives at once with two blocked takers -------------------------
 * 두 수신자가 대기할 때 동시에 두 번 주기 */
static kw_sem_t f_sem;                  /* max 1: the second token has no room, but a taker
                                         * 최댓값이 1이라 두 번째 토큰을 저장할 공간은 없지만 받을 쪽이 있다 */
static volatile uint32_t f_go, f_done, f_woken;
static volatile int f_result;

static void f_taker(void *arg)
{
    (void)arg;
    for (;;)
        if (kw_sem_take(&f_sem, KW_FOREVER) == KW_OK)
            (void)__atomic_add_fetch(&f_woken, 1, __ATOMIC_SEQ_CST);
}

static void f_giver(void *arg)
{
    uint32_t last = 0, now;

    (void)arg;
    for (;;) {
        while ((now = GET(f_go)) == last)
            kw_thread_yield();
        last = now;
        f_result = kw_sem_give(&f_sem);
        PUT(f_done, now);
    }
}

static void test_sem_give_full(void)
{
    uint32_t round, bad = 0, i;
    volatile uint32_t spin;

    if (NC < 2)
        return;
    kw_sem_init(&f_sem, 0, 1);
    start(1, f_taker, NULL, 5, KW_AFFINITY_ANY);
    start(2, f_taker, NULL, 5, KW_AFFINITY_ANY);
    start(3, f_giver, NULL, 10, KW_AFFINITY_ANY);
    for (round = 1; round <= 5000u && bad < BAD_ENOUGH; round++) {
        uint32_t before;
        int r;

        while (GET(f_sem.nwait) != 2u || GET(f_sem.count))      /* both takers wait / 두 수신자가 모두 기다린다 */
            kw_thread_yield();
        before = GET(f_woken);
        PUT(f_go, round);
        for (spin = round % 32u; spin; spin--) { }
        r = kw_sem_give(&f_sem);
        while (GET(f_done) != round)
            kw_thread_yield();
        for (i = 0; r == KW_OK && f_result == KW_OK && GET(f_woken) - before != 2u && i < 6000u; i++) {
            if (i > 1000u)
                usleep(1000);           /* 5 s in steps: the host may run something else first
                                         * 호스트가 다른 작업을 먼저 실행할 수 있어 5 s를 나눠 기다린다 */
            kw_thread_yield();
        }
        if (r != KW_OK || f_result != KW_OK || GET(f_woken) - before != 2u) {
            bad++;
            (void)kw_sem_give(&f_sem);  /* for the taker that was left out / 빠진 수신자를 위한 것 */
        }
    }
    for (i = 1; i < 4u; i++)
        end((int)i);
    kw_sem_init(&f_sem, 1, 1);
    CHECK(kw_sem_give(&f_sem) == KW_EAGAIN);                    /* really full, nobody waits
                                                                 * 실제로 가득 찼고 아무도 기다리지 않는다 */
    report("give refused or lost", bad, round - 1u);
}

/* ---- the short ways through a mutex --------------------------------------
 * mutex의 빠른 경로 */
static kw_mutex_t g_mutex;
static volatile int g_stop;
static uint32_t g_inside, g_total, g_bad, g_turns[4];

static void g_owner(void *arg)
{
    (void)arg;
    (void)kw_mutex_lock(&g_mutex, KW_FOREVER);
    while (!GET(g_stop))
        (void)kw_tick_get();
    (void)kw_mutex_unlock(&g_mutex);
}

static void g_waiter(void *arg)
{
    (void)arg;
    (void)kw_mutex_lock(&g_mutex, 20);
    CHECK(0);                                                   /* it is ended before it runs again
                                                                 * 다시 실행되기 전에 종료된다 */
}

/* The most urgent thread of core 0: the waiter's time runs out while this one keeps the core.
 * 코어 0에서 우선순위가 가장 높은 스레드다. 이 스레드가 코어를 점유하는 동안 대기자의 제한 시간이 끝난다. */
static void g_judge(void *arg)
{
    kw_thread_info_t info;

    (void)arg;
    start(1, g_owner, NULL, 12, KW_CORE(0));
    kw_thread_sleep(2);
    start(2, g_waiter, NULL, 7, KW_CORE(0));
    while (kw_thread_state(&th[2]) != KW_THREAD_BLOCKED)
        kw_thread_sleep(1);
    CHECK(kw_thread_get_info(&th[1], &info) == KW_OK && info.prio == 7);        /* lent by the waiter
         * 대기자가 빌려준 우선순위 */
    while (kw_thread_state(&th[2]) != KW_THREAD_READY) { }
    end(2);
    CHECK(kw_thread_get_info(&th[1], &info) == KW_OK && info.prio == 12);       /* and given back / 다시 돌려줬다 */
    PUT(g_stop, 1);
}

static void test_boost_of_ended(void)
{
    kw_mutex_init(&g_mutex);
    start(3, g_judge, NULL, 1, KW_CORE(0));
    CHECK(kw_thread_join(&th[3], KW_FOREVER) == KW_OK);
    CHECK(kw_thread_join(&th[1], KW_FOREVER) == KW_OK);
    CHECK(g_mutex.owner == NULL && g_mutex.nwait == 0 && !g_mutex.linked);
}

/* Only the owner touches g_inside and g_total.
 * 소유자만 g_inside와 g_total을 건드린다. */
static void g_worker(void *arg)
{
    uint32_t me = (uint32_t)(uintptr_t)arg, i, key;

    for (i = 0; i < 6000u; i++) {
        uint32_t kind = (i * 7u + me) % 8u, bad = 0;
        int r;

        if (kind == 0u) {                                       /* may not block: at once or not at all
                                                                 * 블로킹할 수 없어 즉시 얻거나 포기한다 */
            key = kw_irq_lock();
            r = kw_mutex_lock(&g_mutex, KW_FOREVER);
            kw_irq_unlock(key);
            bad = r != KW_OK && r != KW_EISR;
        } else if (kind == 1u) {
            r = kw_mutex_lock(&g_mutex, KW_NO_WAIT);
            bad = r != KW_OK && r != KW_EAGAIN;
        } else if (kind == 2u) {
            r = kw_mutex_lock(&g_mutex, 1);
            bad = r != KW_OK && r != KW_ETIMEOUT;
        } else {
            r = kw_mutex_lock(&g_mutex, KW_FOREVER);
            bad = r != KW_OK;
        }
        if (r != KW_OK) {
            bad |= kw_mutex_unlock(&g_mutex) != KW_EPERM;
        } else {
            bad |= g_inside++ != 0u || g_mutex.owner != kw_thread_self();
            if (kind == 3u)
                bad |= kw_mutex_lock(&g_mutex, KW_NO_WAIT) != KW_OK || kw_mutex_unlock(&g_mutex) != KW_OK;
            if (kind == 4u)
                kw_thread_yield();
            if (kind == 5u && i % 64u == 0u)
                kw_thread_sleep(1);                             /* long enough for the limit of the others
                                                                 * 다른 쪽의 제한 시간이 끝날 만큼 길다 */
            g_total++;
            g_turns[me]++;
            bad |= --g_inside != 0u;
            bad |= kw_mutex_unlock(&g_mutex) != KW_OK;
        }
        if (bad)
            __atomic_fetch_add(&g_bad, 1u, __ATOMIC_SEQ_CST);
    }
    if (kw_thread_self()->mutexes != 0u || kw_thread_self()->prio != kw_thread_self()->base_prio)
        __atomic_fetch_add(&g_bad, 1u, __ATOMIC_SEQ_CST);
}

static void test_mutex_storm(void)
{
    uint32_t i, turns = 0;

    kw_mutex_init(&g_mutex);
    for (i = 0; i < 4u; i++)
        start((int)i, g_worker, (void *)(uintptr_t)i, (uint8_t)(8u + i / 2u), KW_AFFINITY_ANY);
    for (i = 0; i < 4u; i++) {
        CHECK(kw_thread_join(&th[i], KW_FOREVER) == KW_OK);
        turns += g_turns[i];
    }
    CHECK(turns == g_total);
    CHECK(g_mutex.owner == NULL && g_mutex.nwait == 0 && !g_mutex.linked && kw_list_empty(&g_mutex.waitq));
    report("mutex storm", g_bad, 24000u);
}

/* ---- a switch request whose interrupt is late --------------------------
 * 인터럽트가 늦게 도착하는 전환 요청 */
/* Another core that wants this one to switch sets its flag and then interrupts it. The interrupt has no bound on its
 * delay. Here the flag is up and the interrupt does not come at all: the wait must still give the core away.
 * 다른 코어가 이 코어의 전환을 요청할 때 플래그를 설정한 뒤 인터럽트를 보낸다. 인터럽트 지연에는 상한이 없다. 여기서는
 * 플래그만 설정하고 인터럽트가 아예 오지 않아도 대기 시 코어를 넘겨야 한다. */
static void test_late_ipi(void)
{
    uint32_t round, bad = 0;

    if (NC < 2)
        return;
    for (round = 0; round < 20u && bad < BAD_ENOUGH; round++) {
        kw_key_t key = kw_lock();
        kw_thread_t *cur = kw_current();
        int r;

        kw_cpu_ptr(kw_arch_core_id())->resched = 1;
        cur->wait_result = -99;
        kw_wait_prepare(NULL, 3);
        r = kw_wait_commit(key);
        key = kw_lock();
        if (r != KW_ETIMEOUT || cur->state != KW_ST_RUNNING)
            bad++;                      /* it has returned from the wait without having waited
                                         * 실제로 기다리지 않고 대기에서 복귀했다 */
        if (cur->state == KW_ST_BLOCKED) {
            kw_unblock(cur, KW_OK);
            kw_arch_pend_switch();      /* the late interrupt: it takes the flag down / 뒤늦은 인터럽트가 플래그를 내린다 */
        }
        kw_unlock(key);
    }
    report("wait without a switch", bad, round);
}

/* ---- the first core ----------------------------------------------------
 * 첫 코어 */
/* Core 1 starts while core 0 is still in main(). That needs a kernel in which nothing runs yet: a child process, made
 * before main() has a second host thread. Its exit status is the result.
 * 코어 0이 아직 main() 안에 있을 때 코어 1이 시작한다. 아직 아무것도 실행되지 않은 커널이 필요하므로 main()에서 두 번째 호스트
 * 스레드가 생기기 전에 자식 프로세스를 만든다. 그 종료 상태가 결과다. */
static int start_status = -1;           /* as waitpid() gives it / waitpid()가 반환한 그대로다 */
static volatile int start_entered;

static void start_core(void *arg)
{
    (void)arg;
    PUT(start_entered, 1);
    kw_kernel_start();
}

static void *start_host_thread(void *arg)
{
    kw_sim_isr((uint32_t)(uintptr_t)arg, start_core, NULL);     /* gives the host thread its core number
                                                                 * 호스트 스레드에 코어 번호를 준다 */
    return NULL;
}

static int start_online(uint32_t core) { return GET(kw_cpu_ptr(core)->online); }

static void start_order_child(void)
{
    pthread_t core0, core1;
    int i;

    (void)alarm(100);                   /* never reached unless something hangs: the machine may pause us
                                         * 무언가 멈추지 않는 한 도달하지 않는다. 장비가 잠시 실행을 중단할 수도 있다 */
    kw_kernel_init();
    if (pthread_create(&core1, NULL, start_host_thread, (void *)(uintptr_t)1) != 0)
        _exit(3);
    while (!GET(start_entered))
        usleep(100);
    usleep(20000);
    if (start_online(1))
        _exit(1);                       /* it did not wait for core 0 / 코어 0을 기다리지 않았다 */
    if (pthread_create(&core0, NULL, start_host_thread, (void *)(uintptr_t)0) != 0)
        _exit(3);
    for (i = 0; i < 5000 && !(start_online(0) && start_online(1)); i++)
        usleep(1000);
    _exit(start_online(0) && start_online(1) ? 0 : 2);          /* 2: core 1 waits for ever / 2이면 코어 1이 무한정 기다린다 */
}

__attribute__((constructor)) static void start_order(void)
{
    pid_t child;

    if (NC < 2)
        return;
    child = fork();
    if (child == 0)
        start_order_child();
    if (child < 0 || waitpid(child, &start_status, 0) != child)
        start_status = -1;
}

static void test_start_order(void)
{
    if (NC < 2)
        return;
    if (start_status)
        printf("  start of core 1 before core 0: status 0x%x\n", (unsigned)start_status);
    CHECK(start_status == 0);
}

/* ---- kw_cond_wait() against a signal ------------------------------------
 * kw_cond_wait()와 신호의 경합 */
/* The step in question is a store into the condition variable. Its page is read-only, so the store traps, and the handler
 * holds the waiter there for a while: if the mutex were already free, the signaller would find nobody waiting.
 * 확인할 단계는 조건 변수에 값을 저장하는 순간이다. 페이지가 읽기 전용이라 저장 시 트랩이 발생하고 핸들러가 대기자를 잠시
 * 붙잡는다. mutex가 이미 풀렸다면 신호를 보내는 쪽은 대기자를 찾지 못한다. */
static struct { kw_cond_t cond; } *u_page;
static size_t u_page_size;
static kw_mutex_t u_mutex;
static volatile int u_set, u_tries;
static volatile sig_atomic_t u_traps;

static void u_trap(int sig)
{
    (void)sig;
    if (u_traps++)                          /* anything but the one store: a real fault / 지정한 저장 연산 외에는 실제 폴트다 */
        _exit(3);
    usleep(20000);
    (void)mprotect(u_page, u_page_size, PROT_READ | PROT_WRITE);
}

static void u_signaller(void *arg)
{
    (void)arg;
    for (;;) {
        if (kw_mutex_lock(&u_mutex, KW_NO_WAIT) != KW_OK) {
            PUT(u_tries, 1);
            continue;
        }
        if (GET(u_set)) {
            PUT(u_set, 0);
            CHECK(kw_cond_signal(&u_page->cond) == KW_OK);
            (void)kw_mutex_unlock(&u_mutex);
            return;
        }
        (void)kw_mutex_unlock(&u_mutex);
    }
}

static void test_cond_announced(void)
{
    struct sigaction act, old[2];

    if (NC < 2)
        return;
    u_page_size = (size_t)sysconf(_SC_PAGESIZE);
    u_page = mmap(NULL, u_page_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    CHECK(u_page != MAP_FAILED);
    kw_cond_init(&u_page->cond);
    kw_mutex_init(&u_mutex);
    memset(&act, 0, sizeof(act));
    act.sa_handler = u_trap;
    (void)sigaction(SIGBUS, &act, &old[0]);
    (void)sigaction(SIGSEGV, &act, &old[1]);
    (void)kw_thread_set_affinity(NULL, KW_CORE(0));
    CHECK(kw_mutex_lock(&u_mutex, KW_FOREVER) == KW_OK);
    start(1, u_signaller, NULL, 5, KW_CORE(1));
    while (!GET(u_tries))
        (void)kw_thread_sleep(1);           /* from here on it needs nothing but the mutex / 여기서부터는 mutex만 필요하다 */
    (void)mprotect(u_page, u_page_size, PROT_READ);
    PUT(u_set, 1);
    CHECK(kw_cond_wait(&u_page->cond, &u_mutex, 3000) == KW_OK);
    CHECK(u_traps == 1 && !GET(u_set));
    CHECK(kw_mutex_unlock(&u_mutex) == KW_OK);
    CHECK(kw_thread_join(&th[1], KW_FOREVER) == KW_OK);
    (void)kw_thread_set_affinity(NULL, KW_AFFINITY_ANY);
    (void)sigaction(SIGBUS, &old[0], NULL);
    (void)sigaction(SIGSEGV, &old[1], NULL);
    (void)munmap(u_page, u_page_size);
}

/* ---- delayed work, wanted at once ---------------------------------------
 * 즉시 실행을 요청한 지연 작업 */
static uint32_t dwork_runs;
static void dwork_count(kw_work_t *w) { (void)w; (void)__atomic_add_fetch(&dwork_runs, 1, __ATOMIC_SEQ_CST); }

static void test_dwork_at_once(void)
{
    static kw_dwork_t d;

    kw_dwork_init(&d, dwork_count);
    CHECK(kw_dwork_schedule(&kw_sys_workq, &d, 20) == KW_OK);
    CHECK(kw_dwork_schedule(&kw_sys_workq, &d, 0) == 1);
    CHECK(!d.timer.to.active);
    (void)kw_thread_sleep(60);
    CHECK(GET(dwork_runs) == 1);
}

void kw_test_area_init(void) { CHECK(kw_sys_workq_start() == KW_OK); }

KW_TESTS_BEGIN
    KW_TEST(test_start_order)
    KW_TEST(test_late_ipi)
    KW_TEST(test_abort_entering_wait)
#if !KW_CFG_TICKLESS
    KW_TEST(test_time_monotonic)
#endif
    KW_TEST(test_block_masked)
    KW_TEST(test_poll_race)
    KW_TEST(test_lifetime_sem)
    KW_TEST(test_lifetime_evt)
    KW_TEST(test_lifetime_queue)
    KW_TEST(test_lifetime_stack)
    KW_TEST(test_lifetime_msgq)
    KW_TEST(test_sem_give_full)
    KW_TEST(test_boost_of_ended)
    KW_TEST(test_cond_announced)
    KW_TEST(test_dwork_at_once)
    KW_TEST(test_mutex_storm)
    KW_TEST(test_flush_lifetime)
KW_TESTS_END

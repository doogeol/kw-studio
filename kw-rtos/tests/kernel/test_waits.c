/* A wait that ends without what it was for: time limit, abort, or no permission to block. The thread must have got nothing,
 * and whoever it urged on or held back must learn it at once, not when that thread runs next.
 *
 *   test_masked_and_aborted   a thread that is ended while it has interrupts masked gets KW_EISR, not a lock or a message
 *   test_masked_no_trace      calls that would have to block or switch change nothing, not even for a moment
 *   test_abort_self_masked    a thread that ends itself with interrupts masked goes when it unmasks them
 *   test_boost_ends           a waiter that gives up lends no priority from that moment, though it does not run
 *   test_owner_may_exit       a mutex whose last waiter has given up does not count as one that others wait for
 *   test_writer_gives_up      readers behind a writer enter when it gives up, though it does not run
 *   test_writer_first         and do not enter while it waits
 * 제한 시간, 중단, 블로킹 불가로 원하는 것을 받지 못하고 대기가 끝나는 경우다. 스레드가 아무것도 받지 않아야 하며 그 스레드
 * 때문에 우선순위가 오르거나 진행이 막힌 쪽도 다음 실행까지 기다리지 않고 즉시 알아야 한다. test_masked_and_aborted는
 * 인터럽트를 마스킹한 채 종료된 스레드가 잠금이나 메시지를 받지 않고 KW_EISR을 받는지 본다. test_masked_no_trace는 블로킹이나
 * 전환이 필요한 호출이 잠깐이라도 상태를 바꾸지 않는지 본다. test_abort_self_masked는 마스킹 중 스스로 종료한 스레드가
 * 마스킹을 풀 때 사라지는지 확인한다. test_boost_ends는 대기자가 포기한 순간부터 실행되지 않아도 우선순위를 더 빌려주지 않는지
 * 본다. test_owner_may_exit는 마지막 대기자가 포기한 mutex에 더 이상 대기자가 없는 것으로 보는지 확인한다.
 * test_writer_gives_up은 쓰기 대기자가 포기하면 다시 실행되기 전이라도 그 뒤의 읽기 대기자가 들어가는지 본다.
 * test_writer_first는 쓰기 대기자가 기다리는 동안 읽기 대기자가 진입하지 않는지 본다. */
#include <unistd.h>
#include "kw_test.h"
#include "kw_internal.h"

#define NC KW_CFG_NUM_CORES
#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)

static kw_thread_t th[3];
static uint32_t st[3][2048];
static kw_mutex_t mutex;
static kw_rwlock_t rwlock;
static kw_mbox_t mbox;
static kw_sem_t release;
static uint32_t ready, go, got, what;
static int result;

static void start(int i, void (*fn)(void *), void *arg, uint8_t prio, uint32_t affinity)
{
    CHECK(kw_thread_create(&th[i], "waits", fn, arg, st[i], sizeof(st[i]), prio, affinity) == KW_OK);
}

static void end(int i) { CHECK(kw_thread_join(&th[i], 20000) == KW_OK); }

static void until_blocked(int i)
{
    while (kw_thread_state(&th[i]) != KW_THREAD_BLOCKED)
        (void)kw_thread_sleep(1);
}

/* Somebody else has every object. With `arg` the victim is ended between its mask and its call.
 * 모든 객체를 다른 쪽이 소유한다. `arg`를 주면 대상 스레드가 마스킹한 뒤 호출하기 전에 종료된다. */
static void victim(void *arg)
{
    char data[4];
    kw_mbox_msg_t msg;
    uint32_t key = kw_irq_lock();

    memset(&msg, 0, sizeof(msg));
    msg.data = data;
    msg.size = sizeof(data);
    if (arg && NC == 1)
        (void)kw_thread_abort(kw_thread_self());
    PUT(ready, 1);
    while (NC > 1 && !GET(go))
        kw_arch_cpu_relax();
    result = what == 0 ? kw_mutex_lock(&mutex, KW_FOREVER) : what == 1 ? kw_rwlock_write_lock(&rwlock, KW_FOREVER) :
             what == 2 ? kw_rwlock_read_lock(&rwlock, KW_FOREVER) : what == 3 ? kw_mbox_get(&mbox, &msg, KW_FOREVER) :
                         kw_thread_join(&runner_thread, KW_FOREVER);
    PUT(got, 1);
    kw_irq_unlock(key);
}

static void test_masked_and_aborted(void)
{
    uint32_t aborted;

    (void)kw_thread_set_affinity(NULL, KW_CORE(0));
    kw_mutex_init(&mutex);
    kw_rwlock_init(&rwlock);
    kw_mbox_init(&mbox);
    CHECK(kw_mutex_lock(&mutex, KW_FOREVER) == KW_OK && kw_rwlock_write_lock(&rwlock, KW_FOREVER) == KW_OK);
    for (what = 0; what < 5u; what++)
        for (aborted = 0; aborted < 2u; aborted++) {
            ready = go = got = 0;
            result = 99;
            start(0, victim, aborted ? &ready : NULL, 3, KW_CORE(NC - 1));
            while (!GET(ready))             /* no sleep: the simulation has no ticks while a core is masked
                                             * 코어 하나가 마스킹하면 시뮬레이션에 틱이 없어 sleep을 쓰지 않는다 */
                usleep(50);
            if (aborted && NC > 1)
                CHECK(kw_thread_abort(&th[0]) == KW_OK);
            PUT(go, 1);
            end(0);
            CHECK(got && result == KW_EISR);
            CHECK(mutex.owner == &runner_thread && !mutex.nwait && !mutex.linked && !rwlock.nwait);
        }
    CHECK(kw_mutex_unlock(&mutex) == KW_OK && kw_rwlock_unlock(&rwlock) == KW_OK);
    (void)kw_thread_set_affinity(NULL, KW_AFFINITY_ANY);
}

static void owner(void *arg)            /* arg: it ends without an unlock / arg를 주면 잠금을 풀지 않고 끝난다 */
{
    CHECK(kw_mutex_lock(&mutex, KW_FOREVER) == KW_OK);
    PUT(ready, 1);
    (void)kw_sem_take(&release, KW_FOREVER);
    if (!arg)
        CHECK(kw_mutex_unlock(&mutex) == KW_OK);
}

static void own(void *arg)
{
    kw_mutex_init(&mutex);
    kw_sem_init(&release, 0, 0);
    PUT(ready, 0);
    start(0, owner, arg, 20, KW_AFFINITY_ANY);
    while (!GET(ready))
        (void)kw_thread_sleep(1);
}

static void test_masked_no_trace(void)
{
    uint32_t key, here;
    kw_thread_t *me = kw_thread_self();

    own(NULL);
    key = kw_irq_lock();
    here = kw_core_id();
    CHECK(kw_mutex_lock(&mutex, KW_FOREVER) == KW_EISR);
    CHECK(!mutex.linked && !th[0].owned && th[0].prio == 20 && !kw_cpu_ptr(here)->resched);
    CHECK(kw_thread_suspend(NULL) == KW_EISR);
    CHECK(me->state == KW_THREAD_RUNNING && !me->suspend_req);
    if (NC > 1) {
        CHECK(kw_thread_migrate(NULL, (here + 1u) % NC) == KW_EISR);
        CHECK(kw_thread_get_affinity(NULL) == 0 && kw_thread_get_affinity(me) != KW_CORE((here + 1u) % NC));
    }
    CHECK(kw_thread_migrate(NULL, here) == KW_OK && kw_core_id() == here);      /* nothing to move / 이동할 것이 없다 */
    kw_irq_unlock(key);
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
    kw_sem_give(&release);
    end(0);
}

static void self_aborter(void *arg)
{
    uint32_t key = kw_irq_lock();

    (void)arg;
    CHECK(kw_thread_abort(kw_thread_self()) == KW_OK);
    PUT(got, 1);                        /* comes back: it cannot leave the core / 코어를 떠날 수 없어 복귀한다 */
    kw_irq_unlock(key);
    PUT(got, 2);
}

static void test_abort_self_masked(void)
{
    got = 0;
    start(0, self_aborter, NULL, 5, KW_AFFINITY_ANY);
    end(0);
    CHECK(GET(got) == 1u);
}

static void locker(void *arg)
{
    result = kw_mutex_lock(&mutex, (uint32_t)(uintptr_t)arg);
    if (result == KW_OK)
        (void)kw_mutex_unlock(&mutex);
}

/* The waiter is suspended, so that its time limit ends and it does not run: the owner's boost must go by itself.
 * 대기자를 일시 중지하면 시간이 만료돼도 실행되지 않는다. 소유자의 우선순위 상승은 저절로 해제돼야 한다. */
static void test_boost_ends(void)
{
    own(NULL);
    start(1, locker, (void *)(uintptr_t)30, 2, KW_AFFINITY_ANY);
    until_blocked(1);
    CHECK(th[0].prio == 2 && mutex.linked);
    start(2, locker, (void *)(uintptr_t)KW_FOREVER, 6, KW_AFFINITY_ANY);
    until_blocked(2);
    CHECK(kw_thread_suspend(&th[1]) == KW_OK);
    while (kw_thread_state(&th[1]) != KW_THREAD_SUSPENDED)
        (void)kw_thread_sleep(1);
    CHECK(th[0].prio == 6 && mutex.linked);     /* the other waiter still counts / 다른 대기자는 여전히 센다 */
    CHECK(kw_thread_abort(&th[2]) == KW_OK);
    end(2);
    CHECK(th[0].prio == 20 && !mutex.linked && !th[0].owned);
    result = 99;
    CHECK(kw_thread_resume(&th[1]) == KW_OK);
    end(1);
    CHECK(result == KW_ETIMEOUT && !mutex.nwait);
    kw_sem_give(&release);
    end(0);
    CHECK(!mutex.owner);
}

static int fatal_code;
void kw_fatal_hook(int code, kw_thread_t *thread)       /* overrides the weak default / 약한 기본 정의를 재정의한다 */
{
    (void)thread;
    PUT(fatal_code, code);
}

static void test_owner_may_exit(void)
{
    int aborted;

    for (aborted = 0; aborted < 2; aborted++) {
        own(&ready);
        start(1, locker, (void *)(uintptr_t)(aborted ? KW_FOREVER : 5u), 5, KW_AFFINITY_ANY);
        until_blocked(1);
        if (aborted)
            CHECK(kw_thread_abort(&th[1]) == KW_OK);
        end(1);
        kw_sem_give(&release);
        end(0);
        CHECK(GET(fatal_code) == 0);
    }
}

static void writer(void *arg)
{
    result = kw_rwlock_write_lock(&rwlock, (uint32_t)(uintptr_t)arg);
    if (result == KW_OK)
        (void)kw_rwlock_unlock(&rwlock);
}

static void reader(void *arg)
{
    (void)arg;
    CHECK(kw_rwlock_read_lock(&rwlock, KW_FOREVER) == KW_OK);
    PUT(got, 1);
    CHECK(kw_rwlock_unlock(&rwlock) == KW_OK);
}

/* The runner reads and does not unlock until the reader behind the writer is in.
 * 실행 스레드는 읽기 잠금을 잡고 쓰기 대기자 뒤의 읽기 대기자가 진입할 때까지 풀지 않는다. */
static void test_writer_gives_up(void)
{
    enum { LIMIT, SUSPENDED, ABORT, WAYS } way;

    for (way = LIMIT; way < WAYS; way++) {
        got = 0;
        result = 99;
        kw_rwlock_init(&rwlock);
        CHECK(kw_rwlock_read_lock(&rwlock, KW_FOREVER) == KW_OK);
        start(0, writer, (void *)(uintptr_t)(way == ABORT ? KW_FOREVER : 40u), 5, KW_AFFINITY_ANY);
        until_blocked(0);
        start(1, reader, NULL, 5, KW_AFFINITY_ANY);
        until_blocked(1);
        CHECK(!GET(got));
        if (way == SUSPENDED)
            CHECK(kw_thread_suspend(&th[0]) == KW_OK);
        if (way == ABORT)
            CHECK(kw_thread_abort(&th[0]) == KW_OK);
        CHECK(kw_thread_join(&th[1], 5000) == KW_OK && got == 1u);
        if (way == SUSPENDED)
            CHECK(kw_thread_resume(&th[0]) == KW_OK);
        end(0);
        CHECK(result == (way == ABORT ? 99 : KW_ETIMEOUT));
        CHECK(rwlock.readers == 1u && !rwlock.nwait);
        CHECK(kw_rwlock_unlock(&rwlock) == KW_OK);
        end(1);
    }
}

static void test_writer_first(void)
{
    kw_rwlock_init(&rwlock);
    CHECK(kw_rwlock_read_lock(&rwlock, KW_FOREVER) == KW_OK);
    start(0, writer, (void *)(uintptr_t)KW_FOREVER, 5, KW_AFFINITY_ANY);
    start(1, writer, (void *)(uintptr_t)KW_FOREVER, 5, KW_AFFINITY_ANY);
    until_blocked(0);
    until_blocked(1);
    CHECK(kw_rwlock_read_lock(&rwlock, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_rwlock_read_lock(&rwlock, 3) == KW_ETIMEOUT);
    CHECK(kw_thread_abort(&th[0]) == KW_OK);    /* one of two: the other still goes first
                                                 * 두 명 중 한 명이다. 다른 한 명이 여전히 우선한다 */
    end(0);
    CHECK(kw_rwlock_read_lock(&rwlock, 3) == KW_ETIMEOUT);
    CHECK(kw_rwlock_unlock(&rwlock) == KW_OK);
    end(1);
    CHECK(kw_rwlock_read_lock(&rwlock, KW_NO_WAIT) == KW_OK && kw_rwlock_unlock(&rwlock) == KW_OK);
}

KW_TESTS_BEGIN
    KW_TEST(test_masked_and_aborted)
    KW_TEST(test_masked_no_trace)
    KW_TEST(test_abort_self_masked)
    KW_TEST(test_boost_ends)
    KW_TEST(test_owner_may_exit)
    KW_TEST(test_writer_gives_up)
    KW_TEST(test_writer_first)
KW_TESTS_END

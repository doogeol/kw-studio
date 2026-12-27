/* Triggers (kw/kw_trig.h): the frame, its ISR stage and the standing list.
 *
 *   test_init                 arguments, the register, the names, what destroy refuses
 *   test_list_every_frame     3 functions, 2 wake-ups and 1 work item, each once per frame, in the order of the array; the
 *                             frame starts in a real interrupt handler
 *   test_list_order           the wake-ups and the work keep their place between functions
 *   test_context              what a function is told; the length of the list counts and nothing behind it
 *   test_swap                 1000 swaps of two lists against a source on another core: no frame is mixed, and an old list
 *                             that is said to be free is overwritten at once
 *   test_swap_in_frame        a swap from inside a frame waits for the next one; the last of several counts
 *   test_refire               a fire inside a fire starts no frame
 *   test_misses               a work item that still waits, a full semaphore, no queue, a bad notification
 *   test_notify_not_taken     bits that the thread has not taken yet are no failed wake-up; a semaphore that is full is one
 *   test_numbers_wrap         frame numbers pass zero
 * 트리거(kw/kw_trig.h)의 프레임, ISR 단계, 상시 목록을 시험한다. test_init은 인수, 등록부, 이름과 destroy가 거부하는 경우를
 * 확인한다. test_list_every_frame은 실제 인터럽트 핸들러에서 프레임을 시작해 함수 3개, 깨우기 2개, 작업 항목 1개를 배열
 * 순서대로 프레임마다 한 번씩 실행한다. test_list_order는 깨우기와 작업이 함수 사이에서 순서를 유지하는지 본다. test_context는
 * 함수에 전달되는 정보와 목록 길이까지만 처리하는지 확인한다. test_swap은 다른 코어의 발생원을 상대로 두 목록을 1000번
 * 교체한다. 한 프레임에 목록이 섞이면 안 되며 해제 가능한 이전 목록은 즉시 덮어쓴다. test_swap_in_frame은 프레임 안의 교체가
 * 다음 프레임까지 대기하고 여러 번 교체하면 마지막 것이 적용되는지 본다. test_refire는 트리거 처리 중 다시 발생해도 새
 * 프레임을 시작하지 않는지 본다. test_misses는 아직 대기 중인 작업 항목, 가득 찬 세마포어, 큐 부재, 잘못된 알림을 검사한다.
 * test_notify_not_taken은 스레드가 아직 가져가지 않은 비트는 깨우기 실패로 세지 않고 가득 찬 세마포어는 실패로 세는지
 * 확인한다. test_numbers_wrap은 프레임 번호가 0을 지나는 경우다. */
#include "kw_test.h"
#include <kw/kw_trig.h>

#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)
#define COUNT(x)  (void)__atomic_add_fetch(&(x), 1u, __ATOMIC_SEQ_CST)
#define AWAIT_TICKS 20000u
/* Looks once per tick, and gives up so that a defect fails and does not only run into the time limit.
 * 틱마다 한 번 확인한다. 결함이 시간 초과 대신 검사 실패로 나타나도록 도중에 포기한다. */
#define AWAIT(cond) do { \
        uint32_t left_ = AWAIT_TICKS; \
        int met_; \
        while (!(met_ = (cond) ? 1 : 0) && left_--) \
            (void)kw_thread_sleep(1); \
        CHECK(met_); \
    } while (0)
#define ISR(f, a)      { .fn = (f), .arg = (a), .mode = KW_TRIG_ISR }
#define SEM(s)         { .arg = (s), .mode = KW_TRIG_SEM }
#define NOTIFY(t, b)   { .arg = (t), .bits = (b), .mode = KW_TRIG_NOTIFY }
#define WORK(w)        { .arg = (w), .mode = KW_TRIG_WORK }

static kw_thread_t th[3];
static uint32_t stacks[3][1024];
static kw_workq_t wq;
static uint32_t wq_stack[1024];
static kw_trig_t trig;

/* The last report and their number.
 * 마지막 보고와 총 보고 횟수. */
static uint32_t misses, miss_frame;
static int miss_reason;
static const kw_trig_ent_t *miss_ent;

static void on_miss(const kw_trig_ctx_t *c, int reason)
{
    miss_reason = reason;
    miss_ent = c->ent;
    miss_frame = c->frame;
    CHECK(c->trig == &trig && c->job == NULL && c->late == 0u);
    COUNT(misses);
}

static const kw_trig_cfg_t cfg = { .name = "vsync", .wq = &wq, .on_miss = on_miss, .max_hard = 8, .max_jobs = 8 };

static void fire(void)
{
    uint32_t key = kw_irq_lock();

    kw_trig_fire(&trig);
    kw_irq_unlock(key);
}

static void start(int i, void (*fn)(void *), uint8_t prio)
{
    CHECK(kw_thread_create(&th[i], "t", fn, NULL, stacks[i], sizeof(stacks[i]), prio, KW_AFFINITY_ANY) == KW_OK);
}

void kw_test_area_init(void)
{
    CHECK(kw_workq_start(&wq, "trigwq", wq_stack, sizeof(wq_stack), 5, KW_AFFINITY_ANY) == KW_OK);
}

/* ---- the register ------------------------------------------------------
 * 등록부 */
static void test_init(void)
{
    static const kw_trig_cfg_t none = { .name = "none", .max_jobs = 0 }, other = { .name = "other", .max_jobs = 1 },
                               silent = { .max_jobs = 255 };
    static kw_trig_t a, b, c;

    memset(&a, 0xA5, sizeof(a));                /* the memory may hold anything / 메모리에는 어떤 값이든 있을 수 있다 */
    CHECK(kw_trig_find("vsync") == NULL);
    CHECK(kw_trig_init(NULL, &cfg) == KW_EINVAL && kw_trig_init(&a, NULL) == KW_EINVAL);
    CHECK(kw_trig_init(&a, &none) == KW_EINVAL && kw_trig_find("none") == NULL);
    CHECK(kw_trig_destroy(&a) == KW_EINVAL && kw_trig_destroy(NULL) == KW_EINVAL);
    CHECK(kw_trig_init(&a, &cfg) == KW_OK && kw_trig_init(&b, &silent) == KW_OK && kw_trig_init(&c, &other) == KW_OK);
    CHECK(kw_trig_frame(&a) == 0u && kw_trig_done(&a) == 0u);
    CHECK(kw_trig_init(&a, &cfg) == KW_EINVAL && kw_trig_init(&b, &other) == KW_EINVAL);
    CHECK(kw_trig_find("vsync") == &a && kw_trig_find("other") == &c);
    CHECK(kw_trig_find("vsyn") == NULL && kw_trig_find("") == NULL && kw_trig_find(NULL) == NULL);
    CHECK(kw_trig_destroy(&b) == KW_OK);        /* from the middle, the end and the front / 중간, 끝, 맨 앞에서 */
    CHECK(kw_trig_destroy(&b) == KW_EINVAL);
    CHECK(kw_trig_find("vsync") == &a && kw_trig_find("other") == &c);
    CHECK(kw_trig_destroy(&a) == KW_OK && kw_trig_find("vsync") == NULL && kw_trig_find("other") == &c);
    CHECK(kw_trig_init(&a, &cfg) == KW_OK && kw_trig_find("vsync") == &a);
    CHECK(kw_trig_destroy(&a) == KW_OK && kw_trig_destroy(&c) == KW_OK && kw_trig_find("other") == NULL);
}

/* ---- one list, every frame ---------------------------------------------
 * 매 프레임 같은 목록 하나 */
#define FRAMES 200u
static uint32_t step, order_bad, sem_runs, bits_runs, work_runs, seen_bad, not_isr;
static kw_sem_t sem;
static kw_work_t work;

/* arg: the place in the list.
 * arg는 목록 안의 위치다. */
static void nth(const kw_trig_ctx_t *c, void *arg)
{
    if (step != (c->frame - 1u) * 3u + (uint32_t)(uintptr_t)arg)
        order_bad++;
    if (!kw_is_in_isr())
        not_isr++;
    step++;
}

/* Who is woken in frame n finds everything that the functions of frame n wrote.
 * 프레임 n에서 깨어난 쪽은 프레임 n의 함수들이 쓴 내용을 모두 볼 수 있다. */
static void look(uint32_t *runs)
{
    if (GET(step) != kw_trig_frame(&trig) * 3u)
        COUNT(seen_bad);
    COUNT(*runs);
}

static void sem_main(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < FRAMES; i++) {
        CHECK(kw_sem_take(&sem, AWAIT_TICKS) == KW_OK);
        look(&sem_runs);
    }
}

static void bits_main(void *arg)
{
    uint32_t i, got;

    (void)arg;
    for (i = 0; i < FRAMES; i++) {
        CHECK(kw_thread_notify_wait(0x6u, AWAIT_TICKS, &got) == KW_OK && got == 0x6u);
        look(&bits_runs);
    }
}

static void work_fn(kw_work_t *w)
{
    CHECK(w == &work);
    look(&work_runs);
}

static void source(void *arg)
{
    kw_trig_fire((kw_trig_t *)arg);
}

static void test_list_every_frame(void)
{
    static const kw_trig_ent_t ent[] = {
        ISR(nth, (void *)0), ISR(nth, (void *)1), ISR(nth, (void *)2), SEM(&sem), NOTIFY(&th[1], 0x6u), WORK(&work),
    };
    static const kw_trig_set_t set = { ent, 6, 0, 0 };
    static kw_timer_t timer;
    uint32_t n, from = 99;

    misses = 0;
    kw_sem_init(&sem, 0, 1);
    kw_work_init(&work, work_fn);
    kw_timer_init(&timer, source, &trig);
    CHECK(kw_trig_init(&trig, &cfg) == KW_OK);
    CHECK(kw_trig_set_swap(&trig, &set, &from) == 0 && from == 1u);
    start(0, sem_main, 4);
    start(1, bits_main, 6);
    for (n = 1; n <= FRAMES; n++) {
        CHECK(kw_timer_start(&timer, 1, 0) == KW_OK);
        AWAIT(GET(sem_runs) >= n && GET(bits_runs) >= n && GET(work_runs) >= n && kw_trig_done(&trig) == n);
        CHECK(kw_trig_frame(&trig) == n && GET(step) == n * 3u);
        CHECK(GET(sem_runs) == n && GET(bits_runs) == n && GET(work_runs) == n);
    }
    CHECK(kw_thread_join(&th[0], AWAIT_TICKS) == KW_OK && kw_thread_join(&th[1], AWAIT_TICKS) == KW_OK);
    CHECK(order_bad == 0u && seen_bad == 0u && not_isr == 0u && GET(misses) == 0u);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

/* ---- the order of what has no function of its own ----------------------
 * 자체 함수가 없는 항목의 순서 */
static kw_sem_t s1, s2;
static kw_work_t idle_work;
static uint32_t probes;

static void probe(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t place = (uint32_t)(uintptr_t)arg, n = c->frame;

    CHECK(s1.count == (place >= 1u ? n : n - 1u));
    CHECK(s2.count == (place >= 2u ? n : n - 1u));
    CHECK(idle_work.pending == (place >= 3u ? 1u : 0u));
    probes++;
}

static void never(kw_work_t *w)
{
    (void)w;
    CHECK(!"a work item that was taken back runs");
}

static void hold(kw_work_t *w)
{
    (void)w;
    CHECK(kw_sem_take(&sem, AWAIT_TICKS) == KW_OK);
}

static void test_list_order(void)
{
    static const kw_trig_ent_t ent[] = {
        ISR(probe, (void *)0), SEM(&s1), ISR(probe, (void *)1), SEM(&s2), ISR(probe, (void *)2), WORK(&idle_work),
        ISR(probe, (void *)3),
    };
    static const kw_trig_set_t set = { ent, 7, 0, 0 };
    static kw_work_t block;
    uint32_t n;

    misses = 0;
    kw_sem_init(&sem, 0, 1);
    kw_sem_init(&s1, 0, 100);
    kw_sem_init(&s2, 0, 100);
    kw_work_init(&block, hold);
    kw_work_init(&idle_work, never);
    CHECK(kw_work_submit(&wq, &block) == 1);            /* the queue stands still: its items stay where they are
                                                         * 큐가 멈춰 있어 항목들이 제자리에 남는다 */
    AWAIT(GET(block.pending) == 0u);
    CHECK(kw_trig_init(&trig, &cfg) == KW_OK && kw_trig_set_swap(&trig, &set, NULL) == 0);
    for (n = 1; n <= 20u; n++) {
        fire();
        CHECK(kw_work_cancel(&wq, &idle_work) == 1);
    }
    CHECK(probes == 80u && misses == 0u);
    CHECK(kw_sem_give(&sem) == KW_OK && kw_workq_flush(&wq, AWAIT_TICKS) == KW_OK);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

/* ---- what a function sees ----------------------------------------------
 * 함수에 보이는 정보 */
static kw_trig_ctx_t last;
static uint32_t calls;

static void keep(const kw_trig_ctx_t *c, void *arg)
{
    CHECK(arg == &calls);
    CHECK(kw_trig_frame(c->trig) == c->frame && kw_trig_done(c->trig) == c->frame - 1u);
    last = *c;
    calls++;
}

static void wrong(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    CHECK(!"an entry runs that is not in the list");
}

static void test_context(void)
{
    static const kw_trig_ent_t ent[] = { ISR(keep, &calls), ISR(wrong, NULL) };
    static const kw_trig_set_t one = { ent, 1, 0, 0 }, empty = { NULL, 0, 0, 0 };

    CHECK(kw_trig_init(&trig, &cfg) == KW_OK);
    fire();                                             /* no list / 목록 없음 */
    CHECK(kw_trig_frame(&trig) == 1u && kw_trig_done(&trig) == 1u && calls == 0u);
    CHECK(kw_trig_set_swap(&trig, &one, NULL) == 0);
    CHECK(trig.set == &one && trig.next_set == NULL);   /* no frame runs: the old list is not even pointed to
                                                         * 실행 중인 프레임이 없어 이전 목록을 가리키는 포인터조차 없다 */
    fire();
    CHECK(calls == 1u && last.trig == &trig && last.frame == 2u && last.late == 0u && last.job == NULL && last.ent == &ent[0]);
    CHECK(last.t0 == trig.t0);
    CHECK(kw_trig_set_swap(&trig, &empty, NULL) == 0);
    fire();
    CHECK(kw_trig_set_swap(&trig, NULL, NULL) == 0);
    fire();
    CHECK(calls == 1u && kw_trig_frame(&trig) == 4u && kw_trig_done(&trig) == 4u);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

/* ---- swaps -------------------------------------------------------------
 * 목록 교체 */
#define SWAPS 1000u
#define PARTS 4u
struct list {
    kw_trig_set_t set;
    kw_trig_ent_t ent[PARTS];
    uint32_t number;                    /* of the swap that uses it / 이 목록을 쓰는 교체 작업의 것 */
};
static struct list lists[2];
static uint32_t part, part_list, mixed, poisoned, stop, ran[256], ran_frame[256];

static void in_list(const kw_trig_ctx_t *c, void *arg)
{
    const struct list *l = (const struct list *)arg;
    uint32_t i = (uint32_t)(c->ent - l->ent);

    if (i != part || (i != 0u && l->number != part_list))
        COUNT(mixed);
    part_list = l->number;
    part = (part + 1u) % PARTS;
    if (part == 0u) {
        PUT(ran[c->frame % 256u], l->number);
        PUT(ran_frame[c->frame % 256u], c->frame);
    }
}

static void poison(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    COUNT(poisoned);
}

static void make(struct list *l, uint32_t number)
{
    uint32_t i;

    l->number = number;
    for (i = 0; i < PARTS; i++)
        l->ent[i] = (kw_trig_ent_t)ISR(in_list, l);
    l->set = (kw_trig_set_t){ l->ent, PARTS, 0, 0 };
}

static void spoil(struct list *l)
{
    uint32_t i;

    l->number = ~0u;
    for (i = 0; i < PARTS; i++)
        l->ent[i] = (kw_trig_ent_t)ISR(poison, NULL);
    l->set.n_hard = 1;
}

static void source_main(void *arg)
{
    (void)arg;
    while (GET(stop) == 0u) {
        fire();
        kw_thread_yield();
    }
}

static int reached(uint32_t frame)
{
    return (int32_t)(kw_trig_done(&trig) - frame) >= 0;
}

static void test_swap(void)
{
    uint32_t i, from, before = 0, waited = 0;
    int r;

    CHECK(kw_trig_init(&trig, &cfg) == KW_OK);
    make(&lists[0], 0);
    CHECK(kw_trig_set_swap(&trig, &lists[0].set, NULL) == 0);
    start(0, source_main, 10);
    AWAIT(reached(1));
    for (i = 1; i <= SWAPS; i++) {
        struct list *l = &lists[i % 2u], *old = &lists[(i + 1u) % 2u];

        make(l, i);
        r = kw_trig_set_swap(&trig, &l->set, &from);
        CHECK(r == 0 || r == 1);
        if (r == 1) {
            waited++;
            while (!reached(from - 1u))
                kw_thread_yield();
        }
        spoil(old);                                     /* at once, while the source goes on
                                                         * 발생원이 계속 동작하는 동안 즉시 처리한다 */
        CHECK((int32_t)(from - before) >= 0);
        before = from;
        if (i % 3u != 0u)
            continue;                                   /* the next swap may come before a frame has used this list
                                                         * 프레임이 이 목록을 쓰기 전에 다음 교체가 올 수 있다 */
        while (!reached(from))
            kw_thread_yield();
        if (GET(ran_frame[from % 256u]) == from)        /* else 256 frames have passed since
                                                         * 그렇지 않으면 그사이 256프레임이 지났다 */
            CHECK(GET(ran[from % 256u]) == i);
    }
    PUT(stop, 1u);
    CHECK(kw_thread_join(&th[0], AWAIT_TICKS) == KW_OK);
    CHECK(mixed == 0u && poisoned == 0u && part == 0u);
    CHECK(kw_trig_done(&trig) == kw_trig_frame(&trig));
    if (NCORES == 1)
        CHECK(waited == 0u);                            /* a thread never meets a running stage there
                                                         * 그곳에서는 스레드가 실행 중인 단계와 마주치지 않는다 */
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

static uint32_t swap_runs[3];
static int swap_result[2];
static uint32_t swap_from[2], swap_destroy;
static void ran_as(const kw_trig_ctx_t *c, void *arg);
static const kw_trig_ent_t ent_1[] = { ISR(ran_as, (void *)1) }, ent_2[] = { ISR(ran_as, (void *)2) };
static const kw_trig_set_t set_1 = { ent_1, 1, 0, 0 }, set_2 = { ent_2, 1, 0, 0 };

static void ran_as(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    swap_runs[(uintptr_t)arg]++;
}

static void swapper(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    swap_result[0] = kw_trig_set_swap(c->trig, &set_1, &swap_from[0]);
    swap_result[1] = kw_trig_set_swap(c->trig, &set_2, &swap_from[1]);
    swap_destroy = (uint32_t)kw_trig_destroy(c->trig);
}

static void test_swap_in_frame(void)
{
    static const kw_trig_ent_t ent[] = { ISR(swapper, NULL), ISR(ran_as, (void *)0) };
    static const kw_trig_set_t set = { ent, 2, 0, 0 };
    uint32_t from;

    CHECK(kw_trig_init(&trig, &cfg) == KW_OK && kw_trig_set_swap(&trig, &set, NULL) == 0);
    fire();
    CHECK(swap_result[0] == 1 && swap_result[1] == 1 && swap_from[0] == 2u && swap_from[1] == 2u);
    CHECK(swap_destroy == (uint32_t)KW_EBUSY);
    CHECK(swap_runs[0] == 1u && swap_runs[1] == 0u && swap_runs[2] == 0u);      /* frame 1: the old list to its end
         * 프레임 1은 이전 목록을 끝까지 쓴다 */
    fire();
    CHECK(swap_runs[0] == 1u && swap_runs[1] == 0u && swap_runs[2] == 1u);
    CHECK(kw_trig_set_swap(&trig, &set, NULL) == 0);
    fire();                                             /* the lists wait for frame 4 / 목록들이 프레임 4를 기다린다 */
    CHECK(kw_trig_set_swap(&trig, &set_1, &from) == 0 && from == 4u);           /* this takes their place
         * 이것이 그 목록들을 대체한다 */
    fire();
    fire();
    CHECK(swap_runs[0] == 2u && swap_runs[1] == 2u && swap_runs[2] == 1u);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

/* ---- reports -----------------------------------------------------------
 * 보고 */
static uint32_t refire_calls;

static void again(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    refire_calls++;
    kw_trig_fire(c->trig);
    kw_trig_fire(c->trig);
    CHECK(kw_trig_frame(c->trig) == c->frame && kw_trig_done(c->trig) == c->frame - 1u);
}

static void test_refire(void)
{
    static const kw_trig_ent_t ent[] = { ISR(again, NULL) };
    static const kw_trig_set_t set = { ent, 1, 0, 0 };
    uint32_t n;

    misses = 0;
    CHECK(kw_trig_init(&trig, &cfg) == KW_OK && kw_trig_set_swap(&trig, &set, NULL) == 0);
    for (n = 1; n <= 3u; n++) {
        fire();
        CHECK(kw_trig_frame(&trig) == n && kw_trig_done(&trig) == n && refire_calls == n);
        CHECK(misses == n * 2u && miss_reason == KW_TRIG_MISS_REFIRE && miss_ent == NULL && miss_frame == n);
        CHECK(trig.stats.refire == (KW_CFG_TRIG_STATS ? n * 2u : 0u));
    }
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

static void test_misses(void)
{
    static const kw_trig_ent_t bad_work[] = { WORK(&idle_work) }, full[] = { SEM(&s1) }, nobody[] = { NOTIFY(NULL, 1u) };
    static const kw_trig_set_t sets[] = { { bad_work, 1, 0, 0 }, { full, 1, 0, 0 }, { nobody, 1, 0, 0 } };
    static const kw_trig_cfg_t no_queue = { .on_miss = on_miss, .max_jobs = 1 }, silent = { .wq = &wq, .max_jobs = 1 };
    static kw_work_t block;

    misses = 0;
    kw_sem_init(&sem, 0, 1);
    kw_sem_init(&s1, 1, 2);
    kw_work_init(&block, hold);
    kw_work_init(&idle_work, never);
    CHECK(kw_work_submit(&wq, &block) == 1);
    AWAIT(GET(block.pending) == 0u);

    CHECK(kw_trig_init(&trig, &cfg) == KW_OK && kw_trig_set_swap(&trig, &sets[0], NULL) == 0);
    fire();
    CHECK(misses == 0u);
    fire();                                             /* still in the queue from frame 1 / 프레임 1부터 아직 큐에 남아 있다 */
    CHECK(misses == 1u && miss_reason == KW_TRIG_MISS_WORK && miss_ent == &bad_work[0] && miss_frame == 2u);
    CHECK(kw_trig_set_swap(&trig, &sets[1], NULL) == 0);
    fire();
    CHECK(misses == 1u && s1.count == 2u);
    fire();
    CHECK(misses == 2u && miss_reason == KW_TRIG_MISS_WAKE && miss_ent == &full[0] && miss_frame == 4u && s1.count == 2u);
    CHECK(kw_trig_set_swap(&trig, &sets[2], NULL) == 0);
    fire();
    CHECK(misses == 3u && miss_reason == KW_TRIG_MISS_WAKE && miss_ent == &nobody[0] && miss_frame == 5u);
    CHECK(kw_trig_destroy(&trig) == KW_OK);

    CHECK(kw_trig_init(&trig, &silent) == KW_OK && kw_trig_set_swap(&trig, &sets[0], NULL) == 0);
    fire();                                             /* nobody to tell / 알릴 대상이 없다 */
    CHECK(misses == 3u && kw_trig_done(&trig) == 1u && kw_trig_destroy(&trig) == KW_OK);
    CHECK(kw_work_cancel(&wq, &idle_work) == 1);

    CHECK(kw_trig_init(&trig, &no_queue) == KW_OK && kw_trig_set_swap(&trig, &sets[0], NULL) == 0);
    fire();
    CHECK(misses == 4u && miss_reason == KW_TRIG_MISS_WORK && idle_work.pending == 0u);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
    CHECK(kw_sem_give(&sem) == KW_OK && kw_workq_flush(&wq, AWAIT_TICKS) == KW_OK);
}

/* A thread that is far behind: it does not come round between two frames.
 * 크게 뒤처진 스레드다. 두 프레임 사이에 차례가 오지 않는다. */
static uint32_t behind_go;
static void behind_main(void *arg)
{
    uint32_t got = 0;

    (void)arg;
    AWAIT(GET(behind_go) == 1u);
    CHECK(kw_thread_notify_wait(0x6u, KW_NO_WAIT, &got) == KW_OK && got == 0x6u);
}

static void test_notify_not_taken(void)
{
    static const kw_trig_ent_t bits[] = { NOTIFY(&th[0], 0x6u) }, full[] = { SEM(&s1) };
    static const kw_trig_set_t set_bits = { bits, 1, 0, 0 }, set_full = { full, 1, 0, 0 };
    uint32_t i;

    misses = 0;
    PUT(behind_go, 0u);
    kw_sem_init(&s1, 0, 1);
    CHECK(kw_trig_init(&trig, &cfg) == KW_OK && kw_trig_set_swap(&trig, &set_bits, NULL) == 0);
    start(0, behind_main, 5);
    for (i = 0; i < 3u; i++)
        fire();
    CHECK(misses == 0u);
    PUT(behind_go, 1u);
    CHECK(kw_thread_join(&th[0], AWAIT_TICKS) == KW_OK);            /* it finds the bits, once / 비트를 한 번만 확인한다 */
    CHECK(kw_trig_set_swap(&trig, &set_full, NULL) == 0);
    for (i = 0; i < 3u; i++) {
        fire();
        CHECK(misses == i && (i == 0u || (miss_reason == KW_TRIG_MISS_WAKE && miss_ent == &full[0] && miss_frame == 4u + i)));
    }
    CHECK(s1.count == 1u && kw_trig_destroy(&trig) == KW_OK);
}

static uint32_t wrap_runs, wrap_sum;

static void wrapping(const kw_trig_ctx_t *c, void *arg)
{
    wrap_runs++;
    wrap_sum += c->frame;
    if (arg != NULL)
        CHECK(kw_trig_set_swap(c->trig, (const kw_trig_set_t *)arg, NULL) == 1);
}

static void test_numbers_wrap(void)
{
    static const kw_trig_ent_t ent_b[] = { ISR(wrapping, NULL) };
    static const kw_trig_set_t set_b = { ent_b, 1, 0, 0 };
    static const kw_trig_ent_t ent_a[] = { ISR(wrapping, (void *)(uintptr_t)&set_b) };
    static const kw_trig_set_t set_a = { ent_a, 1, 0, 0 };
    uint32_t i, from;

    CHECK(kw_trig_init(&trig, &cfg) == KW_OK);
    trig.seq = trig.done = 0u - 9u;                     /* nobody waits 200 days for it / 이를 위해 200일을 기다릴 수는 없다 */
    for (i = 0; i < 16u; i++) {                         /* even frames: set_a, which asks for set_b in the next one
                                                         * 짝수 프레임의 set_a가 다음 프레임에 set_b를 요청한다 */
        if (i % 2u == 0u)
            CHECK(kw_trig_set_swap(&trig, &set_a, &from) == 0 && from == i - 8u);
        fire();
        CHECK(kw_trig_frame(&trig) == i - 8u && kw_trig_done(&trig) == i - 8u && wrap_runs == i + 1u);
        CHECK(trig.set == (i % 2u == 0u ? &set_a : &set_b));
    }
    CHECK(wrap_sum == 0u - 8u);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

KW_TESTS_BEGIN
    KW_TEST(test_init)
    KW_TEST(test_list_every_frame)
    KW_TEST(test_list_order)
    KW_TEST(test_context)
    KW_TEST(test_swap)
    KW_TEST(test_swap_in_frame)
    KW_TEST(test_refire)
    KW_TEST(test_misses)
    KW_TEST(test_notify_not_taken)
    KW_TEST(test_numbers_wrap)
KW_TESTS_END

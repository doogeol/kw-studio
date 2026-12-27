/* The log on the kernel of the simulation: records and lines, a full ring, several cores at once, every context, and the way
 * to the output through the tick, the idle threads and the system work queue. Also built without the work queue, with the
 * smallest ring.
 * 시뮬레이션 커널에서 로그를 시험한다. 기록과 출력 줄, 가득 찬 링, 여러 코어의 동시 실행, 모든 호출 문맥, 틱과 유휴 스레드,
 * 시스템 작업 큐를 통한 출력 경로를 확인한다. 작업 큐 없이 가장 작은 링을 쓰는 구성으로도 빌드한다. */
#define KW_LOG_LEVEL 3                  /* the limit of this file: KW_LOG_DBG() is not compiled in
                                         * 이 파일의 로그 수준 제한으로 KW_LOG_DBG()는 컴파일에서 빠진다 */
#include <kw/counters.h>
#include <kw/diag.h>
#include <kw/ident.h>
#include <kw/kw_arch.h>
#include <kw/kw_work.h>
#include <kw/log.h>
#include "kw_test_pool.h"
#include "log_lines.h"

#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)
extern uint32_t kw_lock_stat;

/* ---- the output of the log -----------------------------------------------------------------------------
 * 로그 출력 */
enum { CLOSED, BY_HAND, OPEN };         /* never ready; for the thread `hand` only, so that nobody helps; ready
                                         * 항상 준비 안 됨, 다른 스레드가 돕지 못하도록 `hand`만 준비됨, 모두 준비됨 */
static int gate = CLOSED;
static kw_thread_t *hand;
static struct log_seen seen[64];
static uint32_t nseen, broken, nested;
static void (*on_line)(const struct log_seen *s);           /* instead of seen[] / seen[] 대신 사용한다 */

int kw_log_can_output(void)
{
    int g = GET(gate);

    return g == OPEN || (g == BY_HAND && !kw_arch_in_isr() && kw_thread_self() == GET(hand));
}

void kw_log_output(const char *line, uint32_t len)
{
    struct log_seen s = log_read(line, len);

    if (__atomic_add_fetch(&nested, 1, __ATOMIC_SEQ_CST) != 1 || s.type == 0)
        (void)__atomic_add_fetch(&broken, 1, __ATOMIC_SEQ_CST);     /* two at a time, or no line
             * 한 번에 둘씩 오거나 줄이 없다 */
    if (on_line != NULL) {
        on_line(&s);
    } else if (nseen < 64u) {
        seen[nseen] = s;
        PUT(nseen, nseen + 1u);
    }
    (void)__atomic_sub_fetch(&nested, 1, __ATOMIC_SEQ_CST);
}

static uint32_t drain(void)
{
    uint32_t n;

    PUT(hand, kw_thread_self());
    PUT(gate, BY_HAND);
    n = kw_log_flush();
    PUT(gate, CLOSED);
    return n;
}

/* An empty ring as far as the output goes, and nothing seen.
 * 출력할 내용이 없는 빈 링이며 아직 확인한 것이 없다. */
static void fresh(void)
{
    on_line = NULL;
    (void)drain();
    nseen = broken = 0;
}

static int is(uint32_t i, uint32_t level, uint32_t nargs, const char *text)
{
    return i < nseen && seen[i].type == 'L' && (seen[i].v[1] & 15u) == level && seen[i].n == 2u + nargs && strcmp(seen[i].text, text) == 0;
}

/* ---- from the start of the component to the first line --------------------------------------------------
 * 구성 요소 시작부터 첫 줄까지 */
void kw_test_boot(void)
{
    int i;

    KW_LOG_ERR("too early %d", 0);                          /* before kw_diag_init(): dropped / kw_diag_init() 전에는 버린다 */
    CHECK(kw_diag_init() == 0);
    for (i = 0; i < 3; i++)                                 /* they fit into the smallest ring / 가장 작은 링에도 들어간다 */
        KW_LOG_ERR("before %d", i);
    PUT(gate, OPEN);                                        /* a console that is ready before the kernel runs
                                                             * 커널이 실행되기 전에 준비된 콘솔 */
}

/* Records that wait from before the kernel, an output that is ready, and a work queue that starts last: nobody calls the
 * flush by hand.
 * 커널 시작 전부터 기록이 대기하고 출력이 준비된 뒤 작업 큐가 마지막에 시작한다. flush를 직접 호출하지 않는다. */
static void test_log_start(void)
{
    uint32_t i;

    (void)kw_thread_sleep(10);
    CHECK(nseen == 0);
#if KW_CFG_WORKQ
    CHECK(kw_sys_workq_start() == KW_OK);
    (void)kw_thread_sleep(20);
#else
    PUT(gate, OPEN);
    CHECK(kw_log_flush() == 4u);
#endif
    CHECK(nseen == 4 && broken == 0);
    CHECK(seen[0].n == 5 && seen[0].v[2] == kw_build_word() && seen[0].v[3] == 0 && seen[0].v[4] == KW_LOG_FMT_BOOT);
    for (i = 0; i < 3u; i++)
        CHECK(is(1u + i, 1, 1, "before %d") && seen[1u + i].v[2] == i);
    PUT(gate, CLOSED);
}

#if KW_CFG_WORKQ
/* A console that comes up later: nothing is lost before, everything comes afterwards.
 * 콘솔이 늦게 준비돼도 앞선 내용은 유실되지 않고 이후에 모두 출력된다. */
static void test_log_console_late(void)
{
    int i;

    fresh();
    for (i = 0; i < 5; i++)
        KW_LOG_INF("late %d", i);
    (void)kw_thread_sleep(20);
    CHECK(kw_log_flush() == 0 && nseen == 0);
    PUT(gate, OPEN);
    (void)kw_thread_sleep(20);
    CHECK(nseen == 5 && is(4, 3, 1, "late %d") && broken == 0);
    PUT(gate, CLOSED);
}

/* No core ever idles; then nobody does anything but one handler.
 * 모든 코어가 계속 바쁘다가 핸들러 하나만 동작하게 된다. */
static volatile int spin;
static void spinner(void *arg)
{
    (void)arg;
    while (spin)
        (void)kw_tick_get();            /* the simulation takes interrupts here / 시뮬레이션은 여기서 인터럽트를 받는다 */
    (void)kw_sem_give(&done);
}

static void handler_logs(void *arg) { KW_LOG_WRN("handler %d", *(int *)arg); }

static void test_log_busy_and_idle(void)
{
    static kw_timer_t timer;
    static int value = 7;
    uint32_t i;

    fresh();
    PUT(gate, OPEN);
    spin = 1;
    for (i = 0; i < NCORES; i++)
        (void)spawn("spin", spinner, NULL, KW_PRIO_LOWEST, 1u << i);
    (void)kw_thread_sleep(5);
    KW_LOG_INF("busy");
    (void)kw_thread_sleep(20);
    CHECK(nseen == 1 && is(0, 3, 0, "busy"));
    spin = 0;
    wait_done(NCORES);
    kw_timer_init(&timer, handler_logs, &value);
    CHECK(kw_timer_start(&timer, 5, 0) == KW_OK);
    (void)kw_thread_sleep(30);
    CHECK(nseen == 2 && is(1, 2, 1, "handler %d") && seen[1].v[2] == 7);
    CHECK(seen[1].v[0] - seen[0].v[0] < 1000u && seen[1].v[0] <= (uint32_t)kw_tick_get());
    PUT(gate, CLOSED);
}
#endif

/* ---- records and lines ---------------------------------------------------------------------------------
 * 기록과 출력 줄 */
static void test_log_arguments(void)
{
    static const char *const text[] = { "none", "%u", "%u %u", "%u %u %u", "%u %u %u %u", "%u %u %u %u %u", "%u %u %u %u %u %u",
                                        "%u %u %u %u %u %u %u" };
    uint32_t i, k;

    for (i = 0; i < 8u; i++) {                              /* one at a time: the small ring does not hold all
                                                             * 작은 링에 모두 들어가지 않으므로 한 번에 하나씩 처리한다 */
        fresh();
        switch (i) {
        case 0: KW_LOG_ERR("none"); break;
        case 1: KW_LOG_ERR("%u", 1u); break;
        case 2: KW_LOG_ERR("%u %u", 1u, 2u); break;
        case 3: KW_LOG_ERR("%u %u %u", 1u, 2u, 3u); break;
        case 4: KW_LOG_ERR("%u %u %u %u", 1u, 2u, 3u, 4u); break;
        case 5: KW_LOG_ERR("%u %u %u %u %u", 1u, 2u, 3u, 4u, 5u); break;
        case 6: KW_LOG_ERR("%u %u %u %u %u %u", 1u, 2u, 3u, 4u, 5u, 6u); break;
        default: KW_LOG_ERR("%u %u %u %u %u %u %u", 1u, 2u, 3u, 4u, 5u, 6u, 0xFFFFFFFFu); break;
        }
        CHECK(drain() == 1 && nseen == 1 && is(0, 1, i, text[i]));
        for (k = 0; k < i; k++)
            CHECK(seen[0].v[2u + k] == (k == 6u ? 0xFFFFFFFFu : k + 1u));
        CHECK((uint32_t)kw_tick_get() - seen[0].v[0] < 100000u && (seen[0].v[1] >> 4) < NCORES);
    }
}

static void test_log_levels(void)
{
    fresh();
    CHECK(kw_log_level == KW_CFG_LOG_LEVEL);
    KW_LOG_WRN("w");
    KW_LOG_DBG("above the limit of this file");
    CHECK(drain() == 1 && is(0, 2, 0, "w"));
    fresh();
    kw_log_level = KW_LOG_ERR_LEVEL;
    KW_LOG_INF("i");
    KW_LOG_WRN("w");
    KW_LOG_ERR("e");
    CHECK(drain() == 1 && is(0, 1, 0, "e"));
    fresh();
    kw_log_level = 0;
    KW_LOG_ERR("e");
    CHECK(drain() == 0 && nseen == 0);
    kw_log_level = KW_CFG_LOG_LEVEL;
}

/* The numbers of the dictionary and the first 16 addresses are printed as they are.
 * 사전의 번호와 처음 16개 주소는 그대로 출력한다. */
static void test_log_numbers(void)
{
    static const uintptr_t id[] = { KW_LOG_DICT_BASE + 16u, KW_LOG_DICT_BASE + 0xFFFFFu, KW_LOG_FMT_GONE, 15u };
    uint32_t i;

    fresh();
    for (i = 0; i < 4u; i++)
        kw_log_write((const char *)id[i], KW_LOG_ERR_LEVEL << 4);
    CHECK(drain() == 4 && broken == 0);
    for (i = 0; i < 4u; i++)
        CHECK(seen[i].n == 3 && seen[i].v[2] == (uint32_t)id[i] && seen[i].text[0] == '\0');
}

/* One spelling for the types that are `long` on one compiler and `int` on another, in each context; the same source stands in
 * tests/build/diag for the targets.
 * 컴파일러에 따라 `long` 또는 `int`인 타입을 모든 문맥에서 같은 표기로 쓴다. 타깃용으로도 tests/build/diag에 같은 소스가 있다. */
static void test_log_contexts(void)
{
    static kw_spinlock_t lock;
    uint32_t u = 0xFFFFFFFEu, key, before;
    int32_t d = -3;
    uint8_t b = 200;
    static int object;

    fresh();
    KW_LOG_ERR("%x %u %d %p", u, b, d, (void *)&object);
    CHECK(drain() == 1 && is(0, 1, 4, "%x %u %d %p"));
    CHECK(seen[0].v[2] == u && seen[0].v[3] == b && seen[0].v[4] == (uint32_t)d && seen[0].v[5] == (uint32_t)(uintptr_t)&object);
    key = kw_irq_lock();
    before = kw_lock_stat;
    KW_LOG_WRN("masked %u", u);
    CHECK(kw_lock_stat == before || NCORES > 1);            /* the kernel lock stays out of it; others may take it
                                                             * 커널 잠금을 사용하지 않으므로 다른 쪽이 잠금을 잡아도 된다 */
    kw_irq_unlock(key);
    key = kw_spin_lock(&lock);
    KW_LOG_INF("held");
    kw_spin_unlock(&lock, key);
    CHECK(drain() == 2 && is(1, 2, 1, "masked %u") && is(2, 3, 0, "held") && broken == 0);
}

/* ---- a full ring ---------------------------------------------------------------------------------------
 * 가득 찬 링 */
static uint32_t next_seq, expected, lost, wrong, total;

static void check_line(const struct log_seen *s)
{
    uint32_t i, seq = s->v[2];

    if (s->type == 'O') {
        lost += s->v[0];
        expected += s->v[0];
        return;
    }
    wrong += s->type != 'L' || s->n != 3u + seq % 7u || seq != expected || strcmp(s->text, "seq") != 0;
    for (i = 1; i <= seq % 7u; i++)
        wrong += s->v[2u + i] != seq * (i + 1u);
    expected = seq + 1u;
    total++;
}

static void store_next(void)
{
    static const char fmt[] = "seq";
    uint32_t s = next_seq++;

    kw_log_write(fmt, (1u << 4) | (1u + s % 7u), (uintptr_t)s, (uintptr_t)(s * 2u), (uintptr_t)(s * 3u), (uintptr_t)(s * 4u),
                 (uintptr_t)(s * 5u), (uintptr_t)(s * 6u), (uintptr_t)(s * 7u));
}

/* The history ends with the newest record and has no gap.
 * 이력은 최신 기록까지 빈틈없이 이어진다. */
static uint32_t dump_first, dump_n;
static void dump_line(void *ctx, const char *line, uint32_t len)
{
    struct log_seen s = log_read(line, len);

    CHECK(ctx == &dump_n && s.type == 'H');
    if (dump_n++ == 0u)
        dump_first = s.v[2];
    else
        CHECK(s.v[2] == dump_first + dump_n - 1u);
}

static void test_log_full(void)
{
    uint32_t round, i;

    fresh();
    on_line = check_line;
    for (round = 0; round < 1000u; round++) {
        for (i = 1u + (uint32_t)rand() % 40u; i != 0u; i--)
            store_next();
        dump_n = 0;
        if (round > 0u) {                                   /* the ring holds records of this test only
                                                             * 링에는 이 테스트의 기록만 있다 */
            CHECK(kw_log_dump(dump_line, &dump_n) == dump_n && dump_n > 0 && dump_first + dump_n == next_seq);
        }
        if (rand() % 3 == 0)
            (void)drain();
    }
    (void)drain();
    CHECK(wrong == 0 && broken == 0 && expected == next_seq && total + lost == next_seq && lost > 0 && total > 0);
    /* The count of lost records stops at its highest value.
     * 유실된 기록 수는 최댓값에서 더 늘지 않는다. */
    for (i = 0; i < 70000u; i++)
        store_next();
    lost = 0;
    on_line = NULL;
    nseen = 0;
    (void)drain();
    CHECK(seen[0].type == 'O' && seen[0].v[0] == 0xFFFFu && seen[1].type == 'L');
}

#if KW_CFG_WORKQ
/* Each line makes the next record: one run of the output ends all the same, and the tick asks for the next one.
 * 각 출력 줄이 다음 기록을 만들어도 한 번의 출력은 끝나며 틱이 다음 출력을 요청한다. */
static uint32_t echoes;
static void echo(const struct log_seen *s)
{
    (void)s;
    if (++echoes < 1000u)
        KW_LOG_ERR("again");
}

static void test_log_endless(void)
{
    fresh();
    echoes = 0;
    on_line = echo;
    KW_LOG_ERR("first");
    CHECK(drain() == 1 && echoes == 1);
    on_line = NULL;
    PUT(gate, OPEN);
    (void)kw_thread_sleep(20);
    PUT(gate, CLOSED);
    CHECK(nseen == 1 && is(0, 1, 0, "again") && broken == 0);
}
#endif

/* ---- all cores at once ---------------------------------------------------------------------------------
 * 모든 코어 동시 실행 */
#define EACH 10000u
static uint32_t last_of[NCORES], bad_core, came, gone;

static void core_line(const struct log_seen *s)
{
    uint32_t core;

    if (s->type == 'O') {
        gone += s->v[0];
        return;
    }
    came++;
    core = s->v[1] >> 4;
    if (s->type != 'L' || s->n != 5u || core >= NCORES || s->v[2] != core || s->v[4] != ~(s->v[3] * 7u) || s->v[3] <= last_of[core])
        bad_core++;
    else
        last_of[core] = s->v[3];
}

static void core_logs(void *arg)
{
    uint32_t core = (uint32_t)(uintptr_t)arg, i;

    for (i = 1; i <= EACH; i++)
        KW_LOG_ERR("%u %u %x", core, i, ~(i * 7u));
    (void)kw_sem_give(&done);
}

static void core_logs_last(void *arg)
{
    uint32_t core = (uint32_t)(uintptr_t)arg;

    KW_LOG_ERR("%u %u %x", core, EACH + 1u, ~((EACH + 1u) * 7u));
    (void)kw_sem_give(&done);
}

static void test_log_cores(void)
{
    uint32_t i, left = NCORES;

    fresh();
    on_line = core_line;
    for (i = 0; i < NCORES; i++)
        (void)spawn("writer", core_logs, (void *)(uintptr_t)i, 11, 1u << i);
    while (left != 0u) {
        (void)drain();
        left -= kw_sem_take(&done, 1) == KW_OK;
    }
    (void)drain();
    CHECK(bad_core == 0 && broken == 0 && came + gone == NCORES * EACH && came > 0);
    for (i = 0; i < NCORES; i++) {                          /* alone: the others may have overwritten all that a core has stored
                                                             * 한 코어가 저장한 기록을 다른 코어들이 모두 덮어썼을 수도 있다 */
        (void)spawn("last", core_logs_last, (void *)(uintptr_t)i, 11, 1u << i);
        wait_done(1);
        CHECK(drain() == 1 && last_of[i] == EACH + 1u);
    }
    CHECK(bad_core == 0 && broken == 0);
}

#if KW_CFG_MODULES
/* ---- texts that go away --------------------------------------------------------------------------------
 * 사라지는 텍스트 */
static struct { char in[64], behind[8]; } text = { "inside", "behind" };
static char other[8] = "outside";
#define block text.in
static kw_sem_t in_output, go_on;
static volatile int purged;
static uint32_t held_lines;

static void test_log_purge(void)
{
    fresh();
    kw_log_write(block, KW_LOG_ERR_LEVEL << 4);
    kw_log_write(other, KW_LOG_ERR_LEVEL << 4);
    kw_log_write(block + sizeof(block) - 1, KW_LOG_ERR_LEVEL << 4);
    kw_log_write(text.behind, KW_LOG_ERR_LEVEL << 4 | 1u, (uintptr_t)block);
    kw_log_write((const char *)(KW_LOG_DICT_BASE + 99u), KW_LOG_ERR_LEVEL << 4);
    kw_log_purge_range((uintptr_t)block, (uintptr_t)text.behind);
    CHECK(drain() == 5 && broken == 0);
    CHECK(seen[0].v[2] == KW_LOG_FMT_GONE && strcmp(seen[1].text, "outside") == 0 && seen[2].v[2] == KW_LOG_FMT_GONE);
    CHECK(strcmp(seen[3].text, "behind") == 0 && seen[3].n == 3 && seen[3].v[2] == (uint32_t)(uintptr_t)block && seen[4].v[2] == (uint32_t)KW_LOG_DICT_BASE + 99u);
}

static void slow_line(const struct log_seen *s)
{
    held_lines++;
    (void)kw_sem_give(&in_output);
    (void)kw_sem_take(&go_on, KW_FOREVER);
    if (held_lines > 1u)
        CHECK(s->v[2] == KW_LOG_FMT_GONE);
}

static void flusher(void *arg)
{
    (void)arg;
    (void)drain();
    (void)kw_sem_give(&done);
}

static void purger(void *arg)
{
    (void)arg;
    kw_log_purge_range((uintptr_t)block, (uintptr_t)text.behind);
    purged = 1;
    (void)kw_sem_give(&done);
}

/* A record is on its way out: the purge returns when its line is, and no sooner; it does not wait for the lines after it.
 * 기록을 출력 중이면 해당 줄이 다 나가야 삭제 작업이 복귀한다. 그 뒤의 줄까지 기다리지는 않는다. */
static void test_log_purge_waits(void)
{
    fresh();
    kw_sem_init(&in_output, 0, 100);
    kw_sem_init(&go_on, 0, 100);
    on_line = slow_line;
    kw_log_write(block, KW_LOG_ERR_LEVEL << 4);
    kw_log_write(block, KW_LOG_ERR_LEVEL << 4);
    (void)spawn("flusher", flusher, NULL, 11, KW_AFFINITY_ANY);
    CHECK(kw_sem_take(&in_output, 20000) == KW_OK);
    (void)spawn("purger", purger, NULL, 12, KW_AFFINITY_ANY);
    (void)kw_thread_sleep(20);
    CHECK(!purged);
    (void)kw_sem_give(&go_on);
    CHECK(kw_sem_take(&in_output, 20000) == KW_OK);         /* the second line, which stays where it is
                                                             * 그대로 남는 두 번째 줄 */
    wait_done(1);
    CHECK(purged && held_lines == 2);
    (void)kw_sem_give(&go_on);
    wait_done(1);
}

/* The thread that outputs is ended: the next one outputs, before and after the memory of its object goes.
 * 출력 중인 스레드를 종료한다. 해당 스레드 객체의 메모리를 해제하기 전과 후 모두 다음 스레드가 출력한다. */
static void test_log_purge_drainer(void)
{
    kw_thread_t *t;

    fresh();
    on_line = slow_line;
    held_lines = 1;
    kw_log_write((const char *)(uintptr_t)KW_LOG_FMT_GONE, KW_LOG_ERR_LEVEL << 4);
    t = spawn("flusher", flusher, NULL, 11, KW_AFFINITY_ANY);
    CHECK(kw_sem_take(&in_output, 20000) == KW_OK);
    CHECK(kw_thread_abort(t) == KW_OK && kw_thread_join(t, 20000) == KW_OK);
    PUT(nested, 0);
    on_line = NULL;
    KW_LOG_ERR("after");
    CHECK(drain() == 1 && is(0, 1, 0, "after"));
    kw_log_purge_range((uintptr_t)t, (uintptr_t)(t + 1));
    KW_LOG_ERR("later");
    CHECK(drain() == 1 && is(1, 1, 0, "later"));
}
#endif

KW_TESTS_BEGIN
    KW_TEST(test_log_start)
#if KW_CFG_WORKQ
    KW_TEST(test_log_console_late)
    KW_TEST(test_log_busy_and_idle)
#endif
    KW_TEST(test_log_arguments)
    KW_TEST(test_log_levels)
    KW_TEST(test_log_numbers)
    KW_TEST(test_log_contexts)
    KW_TEST(test_log_full)
#if KW_CFG_WORKQ
    KW_TEST(test_log_endless)
#endif
    KW_TEST(test_log_cores)
#if KW_CFG_MODULES
    KW_TEST(test_log_purge)
    KW_TEST(test_log_purge_waits)
    KW_TEST(test_log_purge_drainer)
#endif
KW_TESTS_END

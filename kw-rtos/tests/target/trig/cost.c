/* What the calls of a trigger cost as a function of the number of jobs: tests/emu/run_trig.py cost follows every instruction
 * between mark_on() and mark_off() and finds how long interrupts were masked, and what kw_trig_fire() and the soft stage took.
 * There is no tick, and only the example at the end wakes other threads, so nothing disturbs the numbers. The functions of the
 * jobs are called fn_...: their cycles are not those of the kernel.
 * 작업 수에 따른 트리거 호출 비용을 측정한다. tests/emu/run_trig.py cost가 mark_on()과 mark_off() 사이의 모든 명령을 추적해
 * 인터럽트를 마스킹한 시간과 kw_trig_fire() 및 소프트 단계의 소요 시간을 구한다. 틱이 없고 마지막 예제에서만 다른 스레드를
 * 깨우므로 측정값에 간섭이 없다. 작업 함수 이름은 fn_...이며 함수의 사이클은 커널 비용에 포함하지 않는다. */
#include "../kernel/test_image.h"
#include <kw/drv_arch.h>
#include <kw/kw_trig.h>

#define MAX_JOBS 255u

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, rows;

static kw_trig_t trig;
static kw_trig_job_t job[MAX_JOBS];
static kw_sem_t sem;
static kw_work_t work;
static kw_workq_t wq;
static kw_thread_t t_main, t_high;
static uint32_t s_main[256], s_high[128], s_wq[128];
static volatile uint32_t runs;

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

/* The runner stops at these two addresses. what: the name of the row; line: the jobs that stand in the line; more: those that the
 * call is about, or that are due.
 * 실행기가 이 두 주소에서 멈춘다. what은 행 이름, line은 대기열에 있는 작업 수, more는 호출 대상이나 실행 차례가 된 작업 수다. */
KW_USED __attribute__((noinline, noclone)) void mark_on(const char *what, uint32_t line, uint32_t more)
{
    __asm volatile("" : : "r"(what), "r"(line), "r"(more) : "memory");
}

KW_USED __attribute__((noinline, noclone)) void mark_off(void)
{
    __asm volatile("" : : : "memory");
}

int kw_soc_irq(uint32_t line)
{
    MUST(line == KW_DT_SOURCE_IRQ);
    kw_trig_fire(&trig);
    return 1;
}

static void fn_run(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    runs = runs + 1u;
}

static void on_miss(const kw_trig_ctx_t *c, int reason)
{
    (void)c;
    bad(1000u + (uint32_t)reason);
}

static const kw_trig_cfg_t cfg = {
    .name = "cost", .wq = &wq, .on_miss = on_miss, .max_hard = MAX_JOBS, .max_soft = MAX_JOBS, .max_jobs = MAX_JOBS,
};
static const kw_trig_ent_t e_isr = { fn_run, NULL, 0, KW_TRIG_ISR, 0, 0 }, e_first = { fn_run, NULL, 0, KW_TRIG_ISR, KW_TRIG_F_FIRST, 0 },
                           e_soft = { fn_run, NULL, 0, KW_TRIG_SOFT, 0, 0 };

/* A frame from the pend to the end of its soft stage: both lines are more urgent than any thread.
 * 요청부터 소프트 단계 종료까지 한 프레임이다. 두 라인 모두 모든 스레드보다 우선순위가 높다. */
static void frame(void)
{
    uint32_t n = kw_trig_frame(&trig) + 1u;

    kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
    while (kw_trig_done(&trig) != n) { }
}

/* n jobs, the first one `ahead` frames from now, each one `step` frames behind the one before.
 * 작업 n개 중 첫 작업은 지금부터 `ahead`프레임 뒤에, 나머지는 앞 작업보다 각각 `step`프레임 뒤에 온다. */
static void fill(uint32_t from, uint32_t n, const kw_trig_ent_t *e, uint32_t ahead, uint32_t step, uint16_t period)
{
    uint32_t i;

    for (i = 0; i < n; i++) {
        kw_trig_job_init(&job[from + i], e, period, 0);
        MUST(kw_trig_post_in(&trig, &job[from + i], ahead + i * step, NULL) == KW_OK);
    }
}

static void clear(void)
{
    uint32_t i;

    for (i = 0; i < MAX_JOBS; i++)
        MUST(kw_trig_cancel(&job[i], NULL) != KW_TRIG_RUNNING);
    MUST(trig.n_jobs == 0u && trig.head == NULL && trig.tail == NULL);
}

/* Post job[n] when n jobs are in the line.
 * 대기열에 작업 n개가 있을 때 job[n]을 등록한다. */
static void post(const char *what, uint32_t n, const kw_trig_ent_t *e, uint32_t ahead, uint16_t period)
{
    kw_trig_job_t *j = &job[n];
    int r;

    kw_trig_job_init(j, e, period, 0);
    mark_on(what, n, 1);
    r = kw_trig_post_in(&trig, j, ahead, NULL);
    mark_off();
    MUST(r == KW_OK && trig.n_jobs == n + 1u);
    rows = rows + 1u;
}

/* ---- calls that post, and the one that takes back ----------------------
 * 등록하는 호출과 회수하는 호출 */
static void posts(uint32_t n)
{
    int r;

    fill(0, n, &e_isr, 2, 1, 0);                /* one job per frame / 프레임마다 작업 하나 */
    post("post, last", n, &e_isr, n + 2u, 0);
    mark_on("cancel, last", n, 1);
    r = kw_trig_cancel(&job[n], NULL);
    mark_off();
    MUST(r == KW_TRIG_REMOVED);
    post("post, next frame", n, &e_isr, 1, 0);
    mark_on("cancel, next frame", n, 1);
    r = kw_trig_cancel(&job[n], NULL);
    mark_off();
    MUST(r == KW_TRIG_REMOVED);
    MUST(kw_trig_cancel(&job[n - 1u], NULL) == KW_TRIG_REMOVED && kw_trig_post_in(&trig, &job[n - 1u], n + 5u, NULL) == KW_OK);
    post("post, before the last", n, &e_isr, n + 2u, 0);
    MUST(kw_trig_cancel(&job[n], NULL) == KW_TRIG_REMOVED);
    post("post, repeated", n, &e_isr, 1, 1);
    clear();

    fill(0, n, &e_isr, 2, 0, 0);                /* all for one frame / 모두 한 프레임용 */
    post("post, full frame", n, &e_isr, 2, 0);
    MUST(kw_trig_cancel(&job[n], NULL) == KW_TRIG_REMOVED);
    post("post, first of a full frame", n, &e_first, 2, 0);
    MUST(kw_trig_cancel(&job[n], NULL) == KW_TRIG_REMOVED);
    post("post, repeated, full frame", n, &e_isr, 1, 1);
    clear();
}

static uint32_t now_line;

/* In the ISR stage: one more SOFT job for the frame that runs, whose others wait already.
 * ISR 단계에서 이미 다른 작업이 대기 중인 현재 프레임에 SOFT 작업을 하나 더 넣는다. */
static void fn_post_now(const kw_trig_ctx_t *c, void *arg)
{
    int r;

    (void)arg;
    kw_trig_job_init(&job[now_line], &e_soft, 1, 0);
    mark_on("post, repeated, soft stage of now", now_line, 1);
    r = kw_trig_post(c->trig, &job[now_line], c->frame, NULL);
    mark_off();
    MUST(r == KW_OK);
    rows = rows + 1u;
}

static void post_now(uint32_t n)
{
    static const kw_trig_ent_t ent[] = { { fn_post_now, NULL, 0, KW_TRIG_ISR, 0, 0 } };
    static const kw_trig_set_t set = { ent, 1, 0, 0 };

    now_line = n;
    fill(0, n, &e_soft, 1, 0, 0);
    MUST(kw_trig_set_swap(&trig, &set, NULL) == 0);
    runs = 0;
    frame();
    MUST(runs == n + 1u && kw_trig_set_swap(&trig, NULL, NULL) == 0);
    clear();
}

/* `more` repeated jobs in one bundle, with n in the line.
 * 대기열에 n개가 있는 상태에서 묶음 하나에 반복 작업 `more`개를 넣는다. */
static void commit(uint32_t n, uint32_t more)
{
    kw_trig_txn_t x;
    uint32_t i;
    int r;

    fill(0, n, &e_isr, 2, 1, 0);
    kw_trig_txn_begin(&x, &trig);
    for (i = 0; i < more; i++) {
        kw_trig_job_init(&job[n + i], &e_isr, 1, 0);
        MUST(kw_trig_txn_add(&x, &job[n + i]) == KW_OK);
    }
    mark_on("commit, repeated", n, more);
    r = kw_trig_txn_commit(&x, kw_trig_frame(&trig) + 1u, NULL);
    mark_off();
    MUST(r == KW_OK && trig.n_jobs == n + more);
    rows = rows + 1u;
    clear();
}

/* ---- frames ------------------------------------------------------------
 * 프레임 */
static void fire(const char *what, uint32_t n, uint32_t due, uint32_t expected)
{
    runs = 0;
    mark_on(what, n, due);
    frame();
    mark_off();
    MUST(runs == expected);
    rows = rows + 1u;
}

/* n jobs in the line, `due` of them for the frame.
 * 대기열의 작업 n개 중 `due`개가 이 프레임에서 실행될 차례다. */
static void fires(uint32_t n, uint32_t due)
{
    fill(0, due, &e_isr, 1, 0, 0);
    fill(due, n - due, &e_isr, 3, 1, 0);
    fire("fire, once", n, due, due);
    clear();
    fill(0, due, &e_soft, 1, 0, 0);
    fill(due, n - due, &e_isr, 3, 1, 0);
    fire("fire, once, SOFT", n, due, due);
    clear();
    fill(0, due, &e_isr, 1, 0, 1);              /* back into the line for the next frame
                                                 * 다음 프레임을 위해 대기열에 다시 넣는다 */
    fill(due, n - due, &e_isr, 3, 1, 0);
    fire("fire, attached", n, due, due);
    clear();
    if (n - due < 2u)
        return;
    /* A long period: the job goes back into the line in front of the last one only, so its place takes a walk.
     * 긴 주기를 쓴다. 작업이 대기열의 맨 마지막 작업 바로 앞으로 돌아가므로 그 위치를 찾아 순회해야 한다. */
    fill(0, due, &e_isr, 1, 0, 1000);
    fill(due, n - due - 1u, &e_isr, 3, 1, 0);
    fill(n - 1u, 1, &e_isr, 2000, 0, 0);
    fire("fire, long period", n, due, due);
    clear();
}

/* The example of the specification: 3 functions of the ISR stage, 5 of the soft stage, a thread to wake and a work item; then
 * with 10 attached jobs, half of them SOFT.
 * 명세의 예제는 ISR 단계 함수 3개, 소프트 단계 함수 5개, 깨울 스레드 하나와 작업 항목 하나다. 다음에는 절반이 SOFT인 작업
 * 10개를 연결한다. */
static void example(void)
{
    static const kw_trig_ent_t ent[] = {
        { fn_run, NULL, 0, KW_TRIG_ISR, 0, 0 }, { fn_run, NULL, 0, KW_TRIG_ISR, 0, 0 }, { fn_run, NULL, 0, KW_TRIG_ISR, 0, 0 },
        { NULL, &sem, 0, KW_TRIG_SEM, 0, 0 }, { NULL, &work, 0, KW_TRIG_WORK, 0, 0 },
        { fn_run, NULL, 0, KW_TRIG_SOFT, 0, 0 }, { fn_run, NULL, 0, KW_TRIG_SOFT, 0, 0 }, { fn_run, NULL, 0, KW_TRIG_SOFT, 0, 0 },
        { fn_run, NULL, 0, KW_TRIG_SOFT, 0, 0 }, { fn_run, NULL, 0, KW_TRIG_SOFT, 0, 0 },
    };
    static const kw_trig_set_t set = { ent, 5, 5, 0 };

    fire("example, nothing", 0, 0, 0);
    MUST(kw_trig_set_swap(&trig, &set, NULL) == 0);
    fire("example, list", 0, 0, 8);
    fill(0, 5, &e_isr, 1, 0, 1);
    fill(5, 5, &e_soft, 1, 0, 1);
    fire("example, list and jobs", 10, 10, 18);
    MUST(kw_trig_set_swap(&trig, NULL, NULL) == 0);
    fire("example, jobs", 10, 10, 10);
    clear();
}

/* The threads that the example wakes.
 * 예제에서 깨우는 스레드들. */
static void high_main(void *arg)
{
    (void)arg;
    for (;;)
        (void)kw_sem_take(&sem, KW_FOREVER);
}

static void work_fn(kw_work_t *w) { (void)w; }

static void run(void *arg)
{
    static const uint8_t lines[] = { 1, 16, 63, 127, 254 }, dues[] = { 1, 16, 64, 128, 255 };
    uint32_t i, k;

    (void)arg;
    MUST(kw_arch_irq_enable(KW_DT_SOURCE_IRQ, KW_DT_SOURCE_IRQ_PRIO) == KW_OK);
    for (i = 0; i < sizeof(lines); i++) {
        posts(lines[i]);
        post_now(lines[i]);
        commit(lines[i], 1);
        commit((lines[i] + 1u) / 2u, (lines[i] + 1u) / 2u);
        commit(0, lines[i] + 1u);
    }
    for (i = 0; i < sizeof(dues); i++)
        for (k = 0; k <= i; k++)
            fires(dues[i], dues[k]);
    example();
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&sem, 0, 1);
    kw_work_init(&work, work_fn);
    MUST(kw_trig_init(&trig, &cfg) == KW_OK);
    (void)kw_workq_start(&wq, "trigwq", s_wq, sizeof(s_wq), 2, KW_AFFINITY_ANY);
    (void)kw_thread_create(&t_high, "high", high_main, NULL, s_high, sizeof(s_high), 1, KW_AFFINITY_ANY);
    (void)kw_thread_create(&t_main, "main", run, NULL, s_main, sizeof(s_main), 8, KW_AFFINITY_ANY);
    kw_kernel_start();
    return 0;
}

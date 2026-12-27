/* Posted jobs on the CPU: repeated ones before and behind the standing list, one that wakes a thread, one for a single frame
 * after the other, cancels, and frame numbers that pass zero. The frame starts in the handler of a device line that software
 * pends. The properties are those of tests/kernel/test_trig_jobs.c, in machine code.
 * CPU에서 등록한 작업을 시험한다. 상시 목록 앞뒤의 반복 작업, 스레드를 깨우는 작업, 연속된 일회성 작업, 취소와 0을 지나는
 * 프레임 번호를 다룬다. 소프트웨어가 요청한 장치 라인의 핸들러에서 프레임을 시작한다. tests/kernel/test_trig_jobs.c의 속성을
 * 기계어로 검사한다. */
#include "../kernel/test_image.h"
#include <kw/drv_arch.h>
#include <kw/kw_trig.h>

#define FRAMES 300u
#define START  (0u - 100u)              /* zero comes after 100 frames / 100프레임 뒤에 0이 된다 */

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, frames, first_runs, each_runs, third_runs, once_runs, sem_runs, late, removed, reports;

static kw_trig_t trig;
static kw_trig_job_t j_first, j_each, j_third, j_sem, j_once, j_gone;
static kw_sem_t sem;
static kw_thread_t t_sem, t_main;
static uint32_t s_sem[160], s_main[192];
static volatile uint32_t place, once_frame;

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

void kw_irq_dispatch(uint32_t line)
{
    MUST(line == TEST_LINE && kw_arch_core_id() == KW_CFG_IRQ_CORE);
    place = 0;
    kw_trig_fire(&trig);
}

/* arg: the counter of the job.
 * arg는 작업의 카운터다. */
static void first_fn(const kw_trig_ctx_t *c, void *arg)
{
    MUST(kw_is_in_isr() && c->job == &j_first && place == 0u);
    place = 1;
    (*(volatile uint32_t *)arg)++;
}

static void list_fn(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    MUST(c->job == NULL && place == 1u);
    place = 2;
}

static void job_fn(const kw_trig_ctx_t *c, void *arg)
{
    MUST(place == 2u && c->job != NULL && c->frame == c->job->due && c->frame == kw_trig_frame(c->trig));
    (*(volatile uint32_t *)arg)++;
}

static void once_fn(const kw_trig_ctx_t *c, void *arg)
{
    job_fn(c, arg);
    once_frame = c->frame;
}

static void gone_fn(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    bad(__LINE__);
}

static void sem_main(void *arg)
{
    (void)arg;
    for (;;) {
        MUST(kw_sem_take(&sem, KW_FOREVER) == KW_OK);
        sem_runs++;
    }
}

static void on_miss(const kw_trig_ctx_t *c, int reason)
{
    (void)c;
    (void)reason;
    reports++;
}

static const kw_trig_cfg_t cfg = { .on_miss = on_miss, .max_hard = 6, .max_jobs = 6 };
static const kw_trig_ent_t ent[] = { { list_fn, NULL, 0, KW_TRIG_ISR, 0, 0 } };
static const kw_trig_set_t set = { ent, 1, 0, 0 };

static void prepare(kw_trig_job_t *j, void (*fn)(const kw_trig_ctx_t *, void *), volatile uint32_t *n, uint8_t flags, uint16_t period)
{
    kw_trig_ent_t e = { .fn = fn, .arg = (void *)(uintptr_t)n, .mode = KW_TRIG_ISR, .flags = flags };

    kw_trig_job_init(j, &e, period, 0);
}

static void run(void *arg)
{
    static const kw_trig_ent_t wake = { .arg = &sem, .mode = KW_TRIG_SEM };
    uint32_t n, i, got, from;

    (void)arg;
    trig.seq = trig.done = START;
    prepare(&j_first, first_fn, &first_runs, KW_TRIG_F_FIRST, 1);
    prepare(&j_each, job_fn, &each_runs, 0, 1);
    prepare(&j_third, job_fn, &third_runs, 0, 3);
    prepare(&j_once, once_fn, &once_runs, 0, 0);
    prepare(&j_gone, gone_fn, NULL, 0, 0);
    kw_trig_job_init(&j_sem, &wake, 2, 0);
    MUST(kw_trig_set_swap(&trig, &set, NULL) == 0);
    MUST(kw_trig_attach(&trig, &j_each, &got) == KW_OK && got == START + 1u);
    MUST(kw_trig_attach(&trig, &j_first, NULL) == KW_OK && kw_trig_attach(&trig, &j_third, NULL) == KW_OK);
    MUST(kw_trig_attach(&trig, &j_sem, NULL) == KW_OK);
    MUST(kw_arch_irq_enable(TEST_LINE, 1) == KW_OK);
    for (n = 1; n <= FRAMES; n++) {
        uint32_t now = START + n - 1u;

        if (j_once.trig == NULL)
            MUST(kw_trig_post(&trig, &j_once, now + 2u, &got) == KW_OK && got == now + 2u);
        MUST(kw_trig_post_in(&trig, &j_gone, KW_CFG_TRIG_HORIZON + 1u, NULL) == KW_EINVAL);
        if (kw_trig_post(&trig, &j_gone, now - n % 3u, NULL) == KW_ELATE)
            late++;
        MUST(kw_trig_post_in(&trig, &j_gone, 1u + n % 5u, &got) == KW_OK);
        MUST(kw_trig_cancel(&j_gone, &from) == KW_TRIG_REMOVED && from == got);
        removed++;
        kw_arch_irq_pend(TEST_LINE);
        for (i = 0; i < 1000u && (kw_trig_done(&trig) != now + 1u || sem_runs < (n + 1u) / 2u); i++)
            (void)kw_thread_sleep(1);
        MUST(kw_trig_frame(&trig) == now + 1u && first_runs == n && each_runs == n && third_runs == (n + 2u) / 3u);
        MUST(sem_runs == (n + 1u) / 2u && once_runs == n / 2u && reports == 0u);
        MUST(n % 2u != 0u || once_frame == now + 1u);
        frames = n;
    }
    kw_arch_irq_disable(TEST_LINE);
    kw_arch_irq_sync(TEST_LINE);
    MUST(kw_trig_destroy(&trig) == KW_EBUSY);
    MUST(kw_trig_cancel(&j_first, NULL) == KW_TRIG_REMOVED && kw_trig_cancel(&j_each, NULL) == KW_TRIG_REMOVED);
    MUST(kw_trig_cancel(&j_third, NULL) == KW_TRIG_REMOVED && kw_trig_cancel(&j_sem, NULL) == KW_TRIG_REMOVED);
    MUST(kw_trig_cancel(&j_once, NULL) == KW_TRIG_IDLE && kw_trig_destroy(&trig) == KW_OK);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&sem, 0, 1);
    MUST(kw_trig_init(&trig, &cfg) == KW_OK);
    (void)kw_thread_create(&t_sem, "sem", sem_main, NULL, s_sem, sizeof(s_sem), 3, KW_AFFINITY_ANY);
    (void)kw_thread_create(&t_main, "main", run, NULL, s_main, sizeof(s_main), 8, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

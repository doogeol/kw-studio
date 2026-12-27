/* The example of a display at 240 Hz: a standing list with 3 functions of the ISR stage, 5 of the soft stage, a work item and a
 * thread that is more urgent than all others; 10 attached jobs; and a thread in the background that posts and takes back single
 * jobs up to ten seconds ahead. tests/emu/run_trig.py rate raises the line of the source and measures. Everything has to
 * happen in every one of 1000 frames, in its frame, and nothing may be reported as missed.
 * The CPU has 6 MHz here, so a frame has 25000 cycles: a chip with 100 MHz has 416666.
 * 240 Hz 디스플레이 예제다. 상시 목록에는 ISR 단계 함수 3개, 소프트 단계 함수 5개, 작업 항목 하나와 우선순위가 가장 높은
 * 스레드가 있다. 작업 10개를 연결하고 백그라운드 스레드가 최대 10초 뒤의 일회성 작업을 등록하고 회수한다.
 * tests/emu/run_trig.py rate가 발생원 라인에 인터럽트를 발생시키고 측정한다. 1000개 프레임 모두에서 각 작업이 제 프레임에
 * 실행돼야 하며 누락으로 보고되는 것이 없어야 한다. 여기서는 CPU가 6 MHz라 프레임당 25000사이클이고 100 MHz 칩에서는
 * 416666사이클이다. */
#include "../kernel/test_image.h"
#include <kw/drv_arch.h>
#include <kw/kw_trig.h>

#define FRAMES 1000u
#define PERIOD (KW_CFG_CPU_HZ / 240u)
#define FAR    40u                      /* single jobs at a time / 한 번에 다루는 일회성 작업 수 */

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, ready, frames, reports, high_runs, work_runs, posted, once_runs, taken_back, isr_max, soft_end_max;

static kw_trig_t trig;
static kw_trig_job_t attached[10], far[FAR];
static uint32_t far_due[FAR];
static kw_work_t work;
static kw_workq_t wq;
static kw_thread_t t_main, t_high, t_back;
static uint32_t s_main[192], s_high[160], s_back[192], s_wq[160];
static uint32_t last[18];               /* of each function: the frame of its last run / 함수별 마지막 실행 프레임 */
static volatile uint32_t sink, over;

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

int kw_soc_irq(uint32_t line)
{
    MUST(line == KW_DT_SOURCE_IRQ);
    kw_trig_fire(&trig);
    return 1;
}

static void burn(uint32_t rounds)
{
    while (rounds-- != 0u)
        sink = sink + 1u;
}

/* arg: number of the function. Once in every frame, in time.
 * arg는 함수 번호다. 매 프레임 제때 한 번씩 실행한다. */
static void every(const kw_trig_ctx_t *c, uint32_t i, uint32_t rounds)
{
    MUST(c->trig == &trig && c->late == 0u && c->frame == kw_trig_frame(&trig) && c->frame == last[i] + 1u);
    last[i] = c->frame;
    burn(rounds);
}

static void fn_isr(const kw_trig_ctx_t *c, void *arg) { every(c, (uint32_t)(uintptr_t)arg, 10); }
static void fn_soft(const kw_trig_ctx_t *c, void *arg) { every(c, (uint32_t)(uintptr_t)arg, 20); }

/* A single job: arg is its number.
 * 일회성 작업이며 arg는 그 번호다. */
static void fn_once(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t i = (uint32_t)(uintptr_t)arg;

    MUST(c->job == &far[i] && c->frame == far_due[i] && c->late == 0u);
    once_runs++;
}

/* Woken in the ISR stage: the frame is done when it runs.
 * ISR 단계에서 깨어나지만 실행할 때는 프레임이 끝난 상태다. */
static void high_main(void *arg)
{
    uint32_t got;

    (void)arg;
    for (;;) {
        MUST(kw_thread_notify_wait(1u, KW_FOREVER, &got) == KW_OK);
        high_runs++;
        MUST(kw_trig_frame(&trig) == high_runs && kw_trig_done(&trig) == high_runs);
        burn(100);
    }
}

static void work_fn(kw_work_t *w)
{
    MUST(w == &work);
    work_runs++;
    MUST(kw_trig_frame(&trig) == work_runs);
    burn(200);
}

static void on_miss(const kw_trig_ctx_t *c, int reason)
{
    (void)c;
    (void)reason;
    reports++;
}

static const kw_trig_cfg_t cfg = {
    .name = "vsync", .wq = &wq, .on_miss = on_miss, .isr_budget = PERIOD / 3u, .soft_deadline = PERIOD * 3u / 4u,
    .max_hard = 16, .max_soft = 16, .max_jobs = 64,
};
#define NTH(i) ((void *)(uintptr_t)(i))
static const kw_trig_ent_t ent[] = {
    { fn_isr, NTH(0), 0, KW_TRIG_ISR, 0, 0 }, { fn_isr, NTH(1), 0, KW_TRIG_ISR, 0, 0 }, { fn_isr, NTH(2), 0, KW_TRIG_ISR, 0, 0 },
    { NULL, &t_high, 1, KW_TRIG_NOTIFY, 0, 0 }, { NULL, &work, 0, KW_TRIG_WORK, 0, 0 },
    { fn_soft, NTH(3), 0, KW_TRIG_SOFT, 0, 0 }, { fn_soft, NTH(4), 0, KW_TRIG_SOFT, 0, 0 }, { fn_soft, NTH(5), 0, KW_TRIG_SOFT, 0, 0 },
    { fn_soft, NTH(6), 0, KW_TRIG_SOFT, 0, 0 }, { fn_soft, NTH(7), 0, KW_TRIG_SOFT, 0, 0 },
};
static const kw_trig_set_t set = { ent, 5, 5, 0 };

static volatile uint32_t enough;

/* Posts single jobs for frames anywhere in the next ten seconds, most of them near, and takes some back.
 * 앞으로 10초 안의 임의 프레임에 일회성 작업을 주로 가까운 시점으로 등록하고 일부는 회수한다. */
static void back_main(void *arg)
{
    uint32_t x = 1, i, n, from;

    (void)arg;
    while (enough == 0u) {
        for (i = 0; i < 3u; i++) {
            kw_trig_ent_t e = { fn_once, NULL, 0, KW_TRIG_ISR, 0, 0 };

            x = x * 1664525u + 1013904223u;
            n = (x >> 8) % FAR;
            if (kw_trig_cancel(&far[n], &from) == KW_TRIG_REMOVED) {
                MUST(from == far_due[n]);
                taken_back++;
            }
            e.arg = NTH(n);
            e.mode = (x >> 30 & 1u) != 0u ? KW_TRIG_SOFT : KW_TRIG_ISR;
            kw_trig_job_init(&far[n], &e, 0, 0);
            far_due[n] = kw_trig_frame(&trig) + 2u + ((x >> 28 & 3u) == 0u ? (x >> 4) % 2390u : (x >> 4) % 10u);
            /* A frame has 16 seats for each stage, 5 of them for the attached jobs.
             * 프레임의 각 단계에 16자리가 있고 그중 5자리는 연결된 작업용이다. */
            MUST(kw_trig_post(&trig, &far[n], far_due[n], NULL) == KW_OK);
            posted++;
        }
        burn(x >> 16 & 0x1FFu);
        (void)kw_thread_sleep(1);
    }
}

static void run(void *arg)
{
    uint32_t i, left = 0;

    (void)arg;
    for (i = 0; i < 10u; i++) {
        kw_trig_ent_t e = { i < 5u ? fn_isr : fn_soft, NTH(8u + i), 0, i < 5u ? KW_TRIG_ISR : KW_TRIG_SOFT, 0, 0 };

        kw_trig_job_init(&attached[i], &e, 1, 0);
        MUST(kw_trig_attach(&trig, &attached[i], NULL) == KW_OK);
    }
    MUST(kw_trig_set_swap(&trig, &set, NULL) == 0);
    MUST(kw_arch_irq_enable(KW_DT_SOURCE_IRQ, KW_DT_SOURCE_IRQ_PRIO) == KW_OK);
    (void)kw_thread_create(&t_back, "back", back_main, NULL, s_back, sizeof(s_back), 10, KW_AFFINITY_ANY);
    ready = 1;
    MUST(kw_trig_wait(&trig, FRAMES, 6u * KW_CFG_TICK_HZ) == KW_OK);
    kw_arch_irq_disable(KW_DT_SOURCE_IRQ);
    kw_arch_irq_sync(KW_DT_SOURCE_IRQ);
    (void)kw_thread_sleep(3);                   /* the work item and the thread of the last frame
                                                 * 마지막 프레임의 작업 항목과 스레드 */
    enough = 1;                                 /* else the count below could fall between a call of that thread and its count
                                                 * 그렇지 않으면 해당 스레드의 호출과 횟수 집계 사이에 아래 집계가 끼어들 수
                                                 * 있다 */
    MUST(kw_thread_join(&t_back, KW_CFG_TICK_HZ) == KW_OK);
    frames = kw_trig_frame(&trig);
    isr_max = trig.stats.isr_max;
    soft_end_max = trig.stats.soft_end_max;
    MUST(frames == FRAMES && kw_trig_done(&trig) == FRAMES);
    MUST(high_runs == FRAMES && work_runs == FRAMES && reports == 0u);
    for (i = 0; i < 18u; i++)
        MUST(last[i] == FRAMES);
    for (i = 0; i < 10u; i++)
        MUST(attached[i].missed == 0u);
    for (i = 0; i < FAR; i++)
        left += far[i].trig != NULL;
    MUST(posted == once_runs + taken_back + left && once_runs > 100u && taken_back > 100u);
    MUST(trig.stats.overrun == 0u && trig.stats.dropped == 0u && trig.stats.refire == 0u && trig.stats.late_post == 0u);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    kw_work_init(&work, work_fn);
    MUST(kw_trig_init(&trig, &cfg) == KW_OK);
    (void)kw_workq_start(&wq, "trigwq", s_wq, sizeof(s_wq), 4, KW_AFFINITY_ANY);
    (void)kw_thread_create(&t_high, "high", high_main, NULL, s_high, sizeof(s_high), 1, KW_AFFINITY_ANY);
    (void)kw_thread_create(&t_main, "main", run, NULL, s_main, sizeof(s_main), 8, KW_AFFINITY_ANY);
    kw_kernel_start();
    return 0;
}

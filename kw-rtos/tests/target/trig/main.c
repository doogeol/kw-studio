/* A standing list on the CPU: 3 functions, 2 wake-ups and 1 work item, each exactly once per frame and in the order of the
 * array. The frame starts in the handler of a device line that software pends. Same as test_list_every_frame of
 * tests/kernel/test_trig.c, in machine code.
 * CPU에서 상시 목록을 시험한다. 함수 3개, 깨우기 2개, 작업 항목 1개를 프레임마다 정확히 한 번씩 배열 순서대로 실행한다.
 * 소프트웨어가 요청한 장치 라인의 핸들러에서 프레임을 시작한다. tests/kernel/test_trig.c의 test_list_every_frame과 같은 검사를
 * 기계어로 한다. */
#include "../kernel/test_image.h"
#include <kw/drv_arch.h>
#include <kw/kw_trig.h>

#define FRAMES 200u

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, frames, steps, sem_runs, bits_runs, work_runs, reports;

static kw_trig_t trig;
static kw_sem_t sem;
static kw_work_t work;
static kw_workq_t wq;
static kw_thread_t t_sem, t_bits, t_main;
static uint32_t s_wq[160], s_sem[160], s_bits[160], s_main[160];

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
    kw_trig_fire(&trig);
}

static void nth(const kw_trig_ctx_t *c, void *arg)
{
    MUST(kw_is_in_isr() && c->trig == &trig && c->late == 0u && c->job == NULL);
    MUST(steps == (c->frame - 1u) * 3u + (uint32_t)(uintptr_t)arg);
    steps++;
}

/* Who is woken in a frame finds what its functions wrote.
 * 프레임에서 깨어난 쪽이 해당 프레임의 함수들이 쓴 내용을 확인한다. */
static void look(volatile uint32_t *runs)
{
    MUST(steps == kw_trig_frame(&trig) * 3u);
    (*runs)++;
}

static void sem_main(void *arg)
{
    (void)arg;
    for (;;) {
        MUST(kw_sem_take(&sem, KW_FOREVER) == KW_OK);
        look(&sem_runs);
    }
}

static void bits_main(void *arg)
{
    uint32_t got;

    (void)arg;
    for (;;) {
        MUST(kw_thread_notify_wait(0x6u, KW_FOREVER, &got) == KW_OK && got == 0x6u);
        look(&bits_runs);
    }
}

static void work_fn(kw_work_t *w)
{
    MUST(w == &work);
    look(&work_runs);
}

static void on_miss(const kw_trig_ctx_t *c, int reason)
{
    (void)c;
    (void)reason;
    reports++;
}

static const kw_trig_cfg_t cfg = { .name = "vsync", .wq = &wq, .on_miss = on_miss, .max_hard = 8, .max_jobs = 8 };
static const kw_trig_ent_t ent[] = {
    { nth, (void *)0, 0, KW_TRIG_ISR, 0, 0 }, { nth, (void *)1, 0, KW_TRIG_ISR, 0, 0 }, { nth, (void *)2, 0, KW_TRIG_ISR, 0, 0 },
    { NULL, &sem, 0, KW_TRIG_SEM, 0, 0 }, { NULL, &t_bits, 0x6u, KW_TRIG_NOTIFY, 0, 0 }, { NULL, &work, 0, KW_TRIG_WORK, 0, 0 },
};
static const kw_trig_set_t set = { ent, 6, 0, 0 };

static void run(void *arg)
{
    uint32_t n, i, from;

    (void)arg;
    MUST(kw_trig_find("vsync") == &trig && kw_trig_set_swap(&trig, &set, &from) == 0 && from == 1u);
    MUST(kw_arch_irq_enable(TEST_LINE, 1) == KW_OK);
    for (n = 1; n <= FRAMES; n++) {
        kw_arch_irq_pend(TEST_LINE);
        for (i = 0; i < 1000u && (kw_trig_done(&trig) != n || sem_runs < n || bits_runs < n || work_runs < n); i++)
            (void)kw_thread_sleep(1);
        MUST(kw_trig_frame(&trig) == n && kw_trig_done(&trig) == n && steps == n * 3u);
        MUST(sem_runs == n && bits_runs == n && work_runs == n && reports == 0u);
        frames = n;
    }
    kw_arch_irq_disable(TEST_LINE);
    kw_arch_irq_sync(TEST_LINE);
    MUST(kw_trig_destroy(&trig) == KW_OK && kw_trig_find("vsync") == NULL);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&sem, 0, 1);
    kw_work_init(&work, work_fn);
    MUST(kw_trig_init(&trig, &cfg) == KW_OK);
    (void)kw_workq_start(&wq, "trigwq", s_wq, sizeof(s_wq), 4, KW_AFFINITY_ANY);
    (void)kw_thread_create(&t_sem, "sem", sem_main, NULL, s_sem, sizeof(s_sem), 3, KW_AFFINITY_ANY);
    (void)kw_thread_create(&t_bits, "bits", bits_main, NULL, s_bits, sizeof(s_bits), 5, KW_AFFINITY_ANY);
    (void)kw_thread_create(&t_main, "main", run, NULL, s_main, sizeof(s_main), 8, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

/* Frames that start at any instruction: the runner pends the source line at random, faster than the soft stage can follow, so
 * that a frame begins inside it, between two pieces of its work, or in the kernel's own code of the stage. Whatever happens,
 * the books have to balance: every frame of a job is a run or is missed, every frame of the list runs or is reported.
 * 어느 명령에서든 시작할 수 있는 프레임이다. 실행기가 소프트 단계가 따라갈 수 있는 속도보다 빠르게 무작위로 발생원 라인에
 * 요청한다. 그러면 소프트 단계 안, 두 작업 사이 또는 해당 단계의 커널 코드 안에서 프레임이 시작된다. 언제나 집계가 맞아야
 * 한다. 작업의 각 프레임은 실행 또는 누락으로 집계되고 목록의 각 프레임은 실행되거나 보고돼야 한다. */
#include "../kernel/test_image.h"
#include <kw/drv_arch.h>
#include <kw/kw_trig.h>

#define FRAMES 1500u
#define JOBS   4u
#define ENTRIES 3u

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, frames, overruns, runs, late_runs, drops, sets, partly;

static kw_trig_t trig;
static kw_trig_job_t job[JOBS];
static kw_thread_t t_main;
static uint32_t s_main[224];
static struct { uint32_t last, runs, drops; } tally[JOBS];
static uint32_t entries, list_frame, list_at, spin;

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
    if (kw_trig_frame(&trig) == FRAMES)
        kw_arch_irq_disable(line);
    return 1;
}

/* Now and then a function takes long enough for a frame or two.
 * 때로는 함수 하나가 한두 프레임만큼 오래 걸린다. */
static void work(uint32_t n)
{
    volatile uint32_t left;

    spin = spin * 1664525u + 1013904223u;
    for (left = (spin >> 24) % n; left != 0u; left = left - 1u) { }
}

static void seen(const kw_trig_ctx_t *c, uint32_t i)
{
    MUST((int32_t)(c->frame - tally[i].last) > 0 && (int32_t)(kw_trig_done(&trig) - c->frame) < 0);
    tally[i].last = c->frame;
}

static void job_fn(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t i = (uint32_t)(uintptr_t)arg;

    seen(c, i);
    MUST(c->job == &job[i] && c->late <= ((job[i].e.flags & KW_TRIG_F_RUN_LATE) != 0u ? 1u : 0u));
    tally[i].runs++;
    runs++;
    late_runs += c->late;
    work(40);
}

/* The entries of one frame come one after the other, dropped or not.
 * 한 프레임의 항목은 버려지는지와 관계없이 차례로 이어진다. */
static void entry(const kw_trig_ctx_t *c)
{
    uint32_t i = (uint32_t)(uintptr_t)c->ent->arg;

    MUST(i == 0u ? (int32_t)(c->frame - list_frame) > 0 : c->frame == list_frame && i == list_at + 1u);
    list_frame = c->frame;
    list_at = i;
    entries++;
}

static void list_fn(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    MUST(c->late == 0u);
    entry(c);
    work(30);
}

static void on_miss(const kw_trig_ctx_t *c, int reason)
{
    if (reason == KW_TRIG_MISS_OVERRUN) {
        overruns++;
    } else if (reason == KW_TRIG_MISS_SET) {
        (void)kw_atomic_add((uint32_t *)&sets, 1u);     /* the only report that comes from both stages
                                                         * 두 단계 모두에서 나오는 유일한 보고 */
    } else if (reason == KW_TRIG_MISS_DROP && c->job == NULL) {
        MUST(c->late != 0u);
        entry(c);
        partly++;
    } else if (reason == KW_TRIG_MISS_DROP) {
        uint32_t i = (uint32_t)(uintptr_t)c->ent->arg;

        seen(c, i);
        tally[i].drops++;
        drops++;
    } else {
        MUST(reason == KW_TRIG_MISS_LATE && c->late == 1u);
    }
}

static void run(void *arg)
{
    static const kw_trig_ent_t ent[ENTRIES] = {
        { list_fn, (void *)0, 0, KW_TRIG_SOFT, 0, 0 }, { list_fn, (void *)1, 0, KW_TRIG_SOFT, 0, 0 },
        { list_fn, (void *)2, 0, KW_TRIG_SOFT, 0, 0 },
    };
    static const kw_trig_set_t set = { ent, 0, ENTRIES, 0 };
    uint32_t i;

    (void)arg;
    MUST(kw_trig_set_swap(&trig, &set, NULL) == 0);
    for (i = 0; i < JOBS; i++) {
        kw_trig_ent_t e = { job_fn, (void *)(uintptr_t)i, 0, KW_TRIG_SOFT, 0, 0 };

        e.flags = (uint8_t)(((i & 1u) != 0u ? KW_TRIG_F_RUN_LATE : 0u) | (i < 2u ? KW_TRIG_F_FIRST : 0u));
        kw_trig_job_init(&job[i], &e, 1, 0);
        MUST(kw_trig_attach(&trig, &job[i], NULL) == KW_OK);
    }
    MUST(kw_arch_irq_enable(KW_DT_SOURCE_IRQ, KW_DT_SOURCE_IRQ_PRIO) == KW_OK);
    MUST(kw_trig_wait(&trig, FRAMES, KW_FOREVER) == KW_OK);
    frames = kw_trig_frame(&trig);
    MUST(frames == FRAMES && kw_trig_done(&trig) == FRAMES);
    for (i = 0; i < JOBS; i++) {
        MUST(tally[i].runs + job[i].missed == FRAMES && job[i].due == FRAMES + 1u && tally[i].drops <= job[i].missed);
        MUST(kw_trig_cancel(&job[i], NULL) == KW_TRIG_REMOVED);
    }
    MUST(entries + ENTRIES * sets == ENTRIES * FRAMES);
    MUST(trig.stage == 0u && trig.soft[0] == NULL && kw_trig_destroy(&trig) == KW_OK);
    finish(0);
}

int main(void)
{
    static const kw_trig_cfg_t cfg = { .on_miss = on_miss, .max_soft = JOBS, .max_jobs = JOBS };

    kw_kernel_init();
    MUST(kw_trig_init(&trig, &cfg) == KW_OK);
    (void)kw_thread_create(&t_main, "main", run, NULL, s_main, sizeof(s_main), 8, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

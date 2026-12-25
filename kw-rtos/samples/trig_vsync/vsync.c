/* Work in step with the frames of a display (kw/kw_trig.h).
 *
 * The display raises its line at every vertical sync, and the handler starts a frame of the trigger. What a frame has to do
 * stands in two places:
 *
 *   the scene      a standing list, constant data: 3 functions that write registers in the interrupt, 5 that calculate behind
 *                  it, the wake-up of the most urgent thread and a work item. Another scene is another list
 *   the jobs       10 attached ones, which run in every frame, and some for a certain frame
 *
 * Every function writes its letter into the row of its frame, and at the end the rows are printed. The threads write into the
 * row, too, but into columns of their own, since nothing says which of them comes first on several cores.
 *
 * The display here is a kernel timer that pends the line: every 4 ticks, 250 frames in a second. With a real one, display()
 * and its timer go, and kw_soc_irq(), or the driver of the display, clears the interrupt at the hardware before it calls
 * kw_trig_fire(). */
#include "devicetree_facts.h"
#include <kw/drv_arch.h>
#include <kw/fmt.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_trig.h>
#include <kw/kw_work.h>
#include "vsync.h"

#define FRAMES 12u
#define PERIOD 4u                               /* ticks */

/* Relative to the lowest, because a board chooses the number of levels. */
#define CONTROL_PRIO 1
#define WORK_PRIO    (KW_PRIO_LOWEST / 2)
#define REPORT_PRIO  (KW_PRIO_LOWEST - 1)
_Static_assert(CONTROL_PRIO < WORK_PRIO && WORK_PRIO < REPORT_PRIO, "KW_CFG_PRIO_LEVELS is too small");

static void on_miss(const kw_trig_ctx_t *c, int reason);

static kw_workq_t trig_wq;
static kw_trig_t vsync;
static const kw_trig_cfg_t vsync_cfg = {
    .name = "vsync",
    .wq = &trig_wq,
    .on_miss = on_miss,
    .max_hard = 8, .max_soft = 8,               /* jobs in one frame: 5 attached ones for each stage, and 3 more */
    .max_jobs = 16,                             /* and all together: a post looks at that many with interrupts masked */
};

/* ---- what happened ----------------------------------------------------- */
static struct {
    char stage[2][12];                          /* letters of the ISR stage and of the soft stage, in their order */
    uint8_t n[2];
    char thread, work;
} rows[FRAMES + 1u];
static volatile uint32_t missed;
static volatile int ended;

/* Handlers of one core call it, one after the other: no lock. */
static void note(const kw_trig_ctx_t *c, char letter)
{
    uint32_t s = c->ent->mode == KW_TRIG_SOFT ? 1u : 0u;

    if (c->frame <= FRAMES && rows[c->frame].n[s] < sizeof(rows[0].stage[0]) - 1u)
        rows[c->frame].stage[s][rows[c->frame].n[s]++] = letter;
}

/* The function of nearly every entry: arg points to its letter. */
static void step(const kw_trig_ctx_t *c, void *arg) { note(c, *(const char *)arg); }

/* Something did not run in its frame. A product counts it, or shows it on a pin. */
static void on_miss(const kw_trig_ctx_t *c, int reason)
{
    (void)c;
    (void)reason;
    missed = missed + 1u;
}

/* ---- the scenes -------------------------------------------------------- */
static kw_thread_t control, report;
static kw_work_t log_work;

#define LETTER(s) ((void *)(uintptr_t)(s))      /* a function gets its argument without const */
#define ISR(s)  { step, LETTER(s), 0, KW_TRIG_ISR, 0, 0 }
#define SOFT(s) { step, LETTER(s), 0, KW_TRIG_SOFT, 0, 0 }
#define WAKES   { NULL, &control, 1u, KW_TRIG_NOTIFY, 0, 0 }, { NULL, &log_work, 0, KW_TRIG_WORK, 0, 0 }

/* First what runs in the interrupt, n_hard entries, with the wake-ups behind the functions; then the n_soft of the soft stage. */
static const kw_trig_ent_t day_ent[] = {
    ISR("A"), ISR("B"), ISR("C"), WAKES, SOFT("a"), SOFT("b"), SOFT("c"), SOFT("d"), SOFT("e"),
};
static const kw_trig_ent_t night_ent[] = {
    ISR("N"), WAKES, SOFT("n"), SOFT("o"),
};
static const kw_trig_set_t day = { day_ent, 5, 5, 0 }, night = { night_ent, 3, 2, 0 };

/* ---- the jobs ---------------------------------------------------------- */
static kw_trig_job_t attached[10];              /* 0 to 4 in the ISR stage, 5 to 9 in the soft stage */
static kw_trig_job_t once, measure, evaluate, table, gain, answer;

static void job(kw_trig_job_t *j, void (*fn)(const kw_trig_ctx_t *, void *), const char *letter, uint8_t mode, uint8_t flags,
                uint16_t period, uint16_t count)
{
    kw_trig_ent_t e = { fn, LETTER(letter), 0, mode, flags, 0 };

    kw_trig_job_init(j, &e, period, count);
}

static void must(int r)
{
    if (r != KW_OK)
        kw_fatal_hook(2, NULL);
}

/* An interrupt function decides what the soft stage of its own frame has to do. */
static void measure_isr(const kw_trig_ctx_t *c, void *arg)
{
    note(c, *(const char *)arg);
    must(kw_trig_post(c->trig, &evaluate, c->frame, NULL));
}

/* Before the first frame: everything that is known in advance, by the numbers of the frames. */
static void plan(void)
{
    static const char digits[] = "0123456789";
    kw_trig_txn_t x;
    uint32_t i;

    must(kw_trig_set_swap(&vsync, &day, NULL));                 /* 0: no list was in use */
    for (i = 0; i < 10u; i++) {                                 /* in every frame until it is cancelled */
        job(&attached[i], step, &digits[i], i < 5u ? KW_TRIG_ISR : KW_TRIG_SOFT, 0, 1, 0);
        must(kw_trig_attach(&vsync, &attached[i], NULL));
    }

    job(&once, step, "!", KW_TRIG_ISR, 0, 0, 0);                /* one run, in frame 3 */
    must(kw_trig_post(&vsync, &once, 3, NULL));

    job(&measure, measure_isr, "m", KW_TRIG_ISR, 0, 0, 0);
    job(&evaluate, step, "M", KW_TRIG_SOFT, 0, 0, 0);
    must(kw_trig_post(&vsync, &measure, 4, NULL));

    /* The scene changes in frame 6. Its table has to be written before anything else of that frame, and the gain follows it for
     * three frames: all of it in the same frame, or nothing. */
    job(&table, step, "T", KW_TRIG_ISR, KW_TRIG_F_FIRST, 0, 0);
    job(&gain, step, "g", KW_TRIG_SOFT, 0, 1, 3);
    kw_trig_txn_begin(&x, &vsync);
    (void)kw_trig_txn_add(&x, &table);
    (void)kw_trig_txn_add(&x, &gain);
    kw_trig_txn_set(&x, &night);
    must(kw_trig_txn_commit(&x, 6, NULL));                      /* also tells what kw_trig_txn_add() had to say */
}

/* ---- the threads ------------------------------------------------------- */
static uint32_t answer_frame, cancel_from;
static int answer_result, late_result, cancel_result;

/* The most urgent thread. Woken in the ISR stage of every frame, it runs behind the soft stage. */
static void control_main(void *arg)
{
    uint32_t bits, n = 0;

    (void)arg;
    while (n < FRAMES) {
        must(kw_thread_notify_wait(1u, KW_FOREVER, &bits));
        n = kw_trig_frame(&vsync);
        must(kw_trig_wait(&vsync, n, KW_FOREVER));              /* with several cores: until the soft stage has ended */
        rows[n].thread = '*';
        if (n == 7u) {                                          /* too late for frame 7, in time for frame 9 */
            job(&answer, step, "?", KW_TRIG_ISR, 0, 0, 0);
            late_result = kw_trig_post(&vsync, &answer, n, NULL);
            answer_result = kw_trig_post_in(&vsync, &answer, 2, &answer_frame);
        }
        if (n == 10u)
            cancel_result = kw_trig_cancel(&attached[9], &cancel_from);
    }
}

/* In the thread of the queue: whatever takes long or has to wait. */
static void log_fn(kw_work_t *w)
{
    (void)w;
    rows[kw_trig_frame(&vsync)].work = '*';
}

static void report_main(void *arg)
{
    uint32_t n;

    (void)arg;
    must(kw_thread_join(&control, KW_FOREVER));                 /* it ends with the last frame */
    must(kw_workq_flush(&trig_wq, KW_FOREVER));
    (void)kw_printf("frame  ISR stage   soft stage   thread  work\n");
    for (n = 1; n <= FRAMES; n++)
        (void)kw_printf("%5u  %-10s  %-11s  %c       %c\n", (unsigned)n, rows[n].stage[0], rows[n].stage[1],
                        rows[n].thread != 0 ? rows[n].thread : '-', rows[n].work != 0 ? rows[n].work : '-');
    (void)kw_printf("post for frame 7 in frame 7: %s\n", late_result == KW_ELATE ? "too late" : "?");
    (void)kw_printf("post for two frames later: result %d, frame %u\n", answer_result, (unsigned)answer_frame);
    (void)kw_printf("cancel of job 9: %s, does not run from frame %u on\n", cancel_result == KW_TRIG_REMOVED ? "removed" : "?",
                    (unsigned)cancel_from);
    (void)kw_printf("missed: %u\n", (unsigned)missed);
    ended = 1;
}

/* ---- the display ------------------------------------------------------- */
static kw_timer_t display_timer;

/* The imitation: raises the line, as the hardware does at the vertical sync. */
static void display(void *arg)
{
    (void)arg;
    if (kw_trig_frame(&vsync) < FRAMES)
        kw_arch_irq_pend(KW_DT_VSYNC_IRQ);
}

/* The handler of the lines that no driver has. */
int kw_soc_irq(uint32_t line)
{
    if (line != KW_DT_VSYNC_IRQ)
        return 0;
    kw_trig_fire(&vsync);
    return 1;
}

/* ---- start ------------------------------------------------------------- */
void vsync_start(void)
{
    static uint32_t control_stack[192], work_stack[192], report_stack[256];

    must(kw_trig_init(&vsync, &vsync_cfg));
    kw_work_init(&log_work, log_fn);
    must(kw_workq_start(&trig_wq, "trig_wq", work_stack, sizeof work_stack, WORK_PRIO, KW_AFFINITY_ANY));
    must(kw_thread_create(&control, "control", control_main, NULL, control_stack, sizeof control_stack, CONTROL_PRIO, KW_AFFINITY_ANY));
    must(kw_thread_create(&report, "report", report_main, NULL, report_stack, sizeof report_stack, REPORT_PRIO, KW_AFFINITY_ANY));
    plan();
    must(kw_arch_irq_enable(KW_DT_VSYNC_IRQ, KW_DT_VSYNC_IRQ_PRIO));
    kw_timer_init(&display_timer, display, NULL);
    must(kw_timer_start(&display_timer, PERIOD, PERIOD));
}

int vsync_ended(void) { return ended; }

/* doc/trigger.md: work in step with the frames of a display. The program pends the line of the vertical sync itself and prints
 * what has run in each frame.
 * doc/trigger.md의 예제다. 디스플레이 프레임에 맞춰 작업한다. 프로그램이 수직 동기 라인을 직접 대기 상태로 만들고 각
 * 프레임에서 실행된 내용을 출력한다. */
#include "devicetree_facts.h"
#include "doc_snip.h"
#include <kw/drv_arch.h>
#include <kw/kw_arch.h>
#include <kw/kw_trig.h>
#include <kw/kw_work.h>

/* The QEMU SMP board reserves the vsync label for a pair of physical frame timers.
 * QEMU SMP 보드에서 vsync 라벨은 프레임 타이머 한 쌍을 선택한다. */
#ifdef KW_DT_DOC_VSYNC_IRQ
#define KW_DT_VSYNC_IRQ KW_DT_DOC_VSYNC_IRQ
#define KW_DT_VSYNC_IRQ_PRIO KW_DT_DOC_VSYNC_IRQ_PRIO
#endif

/* What the functions of the page have to do is their name. All of them run in handlers of one core.
 * 페이지의 각 함수 이름이 할 일을 나타낸다. 모두 한 코어의 핸들러에서 실행한다. */
static const char *row[8];
static uint32_t in_row;
static void did(const char *what)
{
    if (in_row < sizeof row / sizeof row[0])
        row[in_row++] = what;
}

/* doc:begin trigger */
static void on_miss(const kw_trig_ctx_t *c, int reason);

static kw_workq_t display_wq;
static kw_trig_t vsync;
static const kw_trig_cfg_t vsync_cfg = {
    .name = "vsync",                    /* modules look for it with kw_trig_find() */
    .wq = &display_wq,                  /* for entries of mode WORK */
    .on_miss = on_miss,
    .max_hard = 8, .max_soft = 8,       /* jobs in one frame: in the ISR stage, in the soft stage */
    .max_jobs = 32,                     /* jobs that are posted at the same time */
};
/* doc:end trigger */

/* doc:begin source */
int kw_soc_irq(uint32_t line)
{
    if (line != KW_DT_VSYNC_IRQ)
        return 0;
    /* a real display: clear the interrupt at its controller here */
    kw_trig_fire(&vsync);
    return 1;
}
/* doc:end source */

/* doc:begin list */
static kw_thread_t control;

static void lut_isr(const kw_trig_ctx_t *c, void *arg)          /* registers that count in this frame */
{
    (void)c;
    (void)arg;
    did("lut");
}

static void gain_soft(const kw_trig_ctx_t *c, void *arg)        /* arithmetic for the next one */
{
    (void)c;
    (void)arg;
    did("gain");
}

static const kw_trig_ent_t day_ent[] = {
    { .fn = lut_isr, .mode = KW_TRIG_ISR },
    { .arg = &control, .bits = 1u, .mode = KW_TRIG_NOTIFY },    /* behind the functions whose results the thread reads */
    { .fn = gain_soft, .mode = KW_TRIG_SOFT },
};
static const kw_trig_set_t day = { .ent = day_ent, .n_hard = 2, .n_soft = 1 };
/* doc:end list */

/* doc:begin thread */
static void control_main(void *arg)
{
    uint32_t bits;

    (void)arg;
    for (;;) {
        (void)kw_thread_notify_wait(1u, KW_FOREVER, &bits);
        /* The frame is kw_trig_frame(&vsync). With one core its soft stage has ended, too. */
    }
}
/* doc:end thread */

/* doc:begin once */
static kw_trig_job_t flash;             /* belongs to the kernel until the job has run */

static void flash_isr(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    did("flash");
}

static int flash_soon(void)
{
    static const kw_trig_ent_t e = { .fn = flash_isr, .mode = KW_TRIG_ISR };
    uint32_t frame;
    int r;

    kw_trig_job_init(&flash, &e, 0, 0);                         /* period 0: one run */
    r = kw_trig_post_in(&vsync, &flash, 2, &frame);             /* two frames from now; 1 is the next one */
    if (r == KW_OK)
        doc_print("flash will run in frame %u\n", frame);
    return r;
}
/* doc:end once */

/* doc:begin exact */
static int flash_at(uint32_t frame)
{
    int r = kw_trig_post(&vsync, &flash, frame, NULL);

    if (r == KW_ELATE)
        doc_print("frame %u has started already\n", frame);     /* nothing is posted: another frame, or not at all */
    return r;
}
/* doc:end exact */

/* doc:begin attach */
static kw_trig_job_t meter;

static void meter_isr(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    did("meter");
}

static int meter_on(void)
{
    static const kw_trig_ent_t e = { .fn = meter_isr, .mode = KW_TRIG_ISR };

    kw_trig_job_init(&meter, &e, 1, 0);                         /* every frame, without an end */
    return kw_trig_attach(&vsync, &meter, NULL);
}

static void meter_off(void)
{
    if (kw_trig_cancel(&meter, NULL) == KW_TRIG_RUNNING)        /* another core is in the function */
        (void)kw_trig_job_wait(&meter, KW_FOREVER);
    /* The memory of the job is free from here on. */
}
/* doc:end attach */

/* doc:begin now */
static kw_trig_job_t measure, evaluate;

static void evaluate_soft(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    if (c->late != 0u)                                          /* only with KW_TRIG_F_RUN_LATE: the next frame runs already */
        return;
    did("evaluate");
}

static void measure_isr(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    did("measure");
    (void)kw_trig_post(c->trig, &evaluate, c->frame, NULL);     /* for the soft stage of this very frame */
}
/* doc:end now */

static void measure_soon(void)
{
    static const kw_trig_ent_t m = { .fn = measure_isr, .mode = KW_TRIG_ISR };
    static const kw_trig_ent_t e = { .fn = evaluate_soft, .mode = KW_TRIG_SOFT, .flags = KW_TRIG_F_RUN_LATE };

    kw_trig_job_init(&measure, &m, 0, 0);
    kw_trig_job_init(&evaluate, &e, 0, 0);
    (void)kw_trig_post_in(&vsync, &measure, 1, NULL);
}

static void night_soft(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    did("night");
}

static void table_isr(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    did("table");
}

static void fade_soft(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    did("fade");
}

/* doc:begin bundle */
static const kw_trig_ent_t night_ent[] = { { .fn = night_soft, .mode = KW_TRIG_SOFT } };
static const kw_trig_set_t night = { .ent = night_ent, .n_hard = 0, .n_soft = 1 };
static kw_trig_job_t table, fade;

static int go_to_night(uint32_t *from)
{
    static const kw_trig_ent_t e_table = { .fn = table_isr, .mode = KW_TRIG_ISR, .flags = KW_TRIG_F_FIRST };
    static const kw_trig_ent_t e_fade = { .fn = fade_soft, .mode = KW_TRIG_SOFT };
    kw_trig_txn_t x;

    kw_trig_job_init(&table, &e_table, 0, 0);
    kw_trig_job_init(&fade, &e_fade, 1, 3);                     /* every frame, three times */
    kw_trig_txn_begin(&x, &vsync);
    (void)kw_trig_txn_add(&x, &table);                          /* an error comes back from kw_trig_txn_commit() */
    (void)kw_trig_txn_add(&x, &fade);
    kw_trig_txn_set(&x, &night);
    return kw_trig_txn_commit(&x, kw_trig_frame(&vsync) + 1u, from);    /* KW_ELATE: that frame has started meanwhile */
}
/* doc:end bundle */

/* doc:begin swap */
static void show(const kw_trig_set_t *scene)
{
    uint32_t from;

    if (kw_trig_set_swap(&vsync, scene, &from) != 0)            /* the frame before `from` still uses the old list */
        (void)kw_trig_wait(&vsync, from - 1u, KW_FOREVER);
    /* The memory of the old list is free from here on. */
}
/* doc:end swap */

/* doc:begin miss */
static uint32_t misses[KW_TRIG_MISS_REFIRE + 1];

static void on_miss(const kw_trig_ctx_t *c, int reason)         /* in a handler: short, never waits */
{
    (void)c;                                                    /* c->frame, c->job and c->ent say which work it was */
    misses[reason]++;
}
/* doc:end miss */

static void frames(uint32_t n)
{
    while (n-- != 0u) {
        uint32_t frame = kw_trig_frame(&vsync) + 1u, i;

        in_row = 0;
        kw_arch_irq_pend(KW_DT_VSYNC_IRQ);
        (void)kw_trig_wait(&vsync, frame, KW_FOREVER);
        doc_print("frame %u:", frame);
        for (i = 0; i < in_row; i++)
            doc_print(" %s", row[i]);
        doc_print("\n");
    }
}

void doc_main(void)
{
    static uint32_t control_stack[192], work_stack[192];
    uint32_t from = 0, i, n = 0;

    /* doc:begin start */
    (void)kw_workq_start(&display_wq, "display", work_stack, sizeof work_stack, 4, KW_AFFINITY_ANY);
    if (kw_trig_init(&vsync, &vsync_cfg) != KW_OK)              /* the soft stage did not get its line: a mistake of the board */
        kw_fatal_hook(2, NULL);
    (void)kw_thread_create(&control, "control", control_main, NULL, control_stack, sizeof control_stack, 1, KW_AFFINITY_ANY);
    (void)kw_trig_set_swap(&vsync, &day, NULL);
    (void)kw_arch_irq_enable(KW_DT_VSYNC_IRQ, KW_DT_VSYNC_IRQ_PRIO);
    /* doc:end start */
    frames(1);
    (void)flash_soon();
    (void)meter_on();
    frames(2);
    (void)flash_at(kw_trig_frame(&vsync));
    meter_off();
    measure_soon();
    frames(1);
    if (go_to_night(&from) == KW_OK)
        doc_print("night from frame %u on\n", from);
    frames(4);
    show(&day);
    frames(1);
    for (i = 0; i < sizeof misses / sizeof misses[0]; i++)
        n += misses[i];
    doc_print("missed: %u\n", n);
}

/* The soft stage of a trigger on the CPU: the order of a frame, frames that start in the middle of the stage, threads that wait,
 * and the tick, which waits for the stage and must not get lost. The driver core serves the line of the stage; the handler of
 * the source is here, and more urgent: pended by a soft function it runs at once, inside that function. The properties are
 * those of tests/kernel/test_trig_soft.c, in machine code and with real nesting. */
#include "../kernel/test_image.h"
#include <kw/drv_arch.h>
#include <kw/kw_trig.h>

#define ORDER_FRAMES 100u
#define DROP_ROUNDS  60u
#define WAIT_FRAMES  50u
#define TICK_FRAMES  200u

/* A free-running count of clock cycles, valid on the core of the interrupts. The machines of QEMU have no cycle counter in the
 * CPU, but a timer. */
#ifdef KW_DT_TIMER0_REG_BASE
#define SOURCE_IRQ      KW_DT_TIMER0_IRQ
#define SOURCE_IRQ_PRIO KW_DT_TIMER0_IRQ_PRIO
#define TIMER(reg)      (*(volatile uint32_t *)(KW_DT_TIMER0_REG_BASE + (reg)))
static void clock_on(void) { TIMER(0x4) = 0xFFFFFFFFu; TIMER(0x8) = 0xFFFFFFFFu; TIMER(0x0) = 1u; }
static uint32_t cycles_now(void) { return 0u - TIMER(0x4); }
#else
#define SOURCE_IRQ      KW_DT_SOURCE_IRQ
#define SOURCE_IRQ_PRIO KW_DT_SOURCE_IRQ_PRIO
static void clock_on(void) { }
#ifndef __ARM_ARCH_6M__
static uint32_t cycles_now(void) { return kw_arch_cycles_local(); }
#endif
#endif
#define TICK_CYCLES     (KW_CFG_CPU_HZ / KW_CFG_TICK_HZ)

/* The runner reads these. */
KW_USED volatile uint32_t failed_at, order_frames, sem_runs, nested, drops, lates, sets, overruns, wait_runs, job_waits;

static kw_trig_t trig;
static kw_trig_job_t j_first, j_last, j_long, j_drop, j_late, j_spin;
static kw_sem_t sem;
static kw_thread_t t_sem, t_wait[2], t_main;
static uint32_t s_sem[160], s_wait[2][160], s_main[224];
static volatile uint32_t place, nest, stage_on;

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

int kw_soc_irq(uint32_t line)
{
    MUST(line == SOURCE_IRQ && kw_arch_core_id() == KW_CFG_IRQ_CORE);
    kw_trig_fire(&trig);
    return 1;
}

/* A frame with everything that belongs to it, and with those that start inside it. */
static void frame(void)
{
    uint32_t n = kw_trig_frame(&trig) + 1u;

    kw_arch_irq_pend(SOURCE_IRQ);
    MUST(kw_trig_wait(&trig, n, 1000) == KW_OK);
    MUST(kw_trig_wait(&trig, kw_trig_frame(&trig), 1000) == KW_OK);
    MUST(kw_trig_done(&trig) == kw_trig_frame(&trig) && stage_on == 0u);
}

/* ---- the order --------------------------------------------------------- */
/* arg: the place in the frame. */
static void nth(const kw_trig_ctx_t *c, void *arg)
{
    MUST(kw_is_in_isr() && c->late == 0u && place == (uint32_t)(uintptr_t)arg);
    MUST(kw_trig_done(&trig) == c->frame - 1u);
    place = place + 1u;
}

/* Woken in the ISR stage, more urgent than any thread, on the core of the stages: and still behind the last soft function. */
static void sem_main(void *arg)
{
    (void)arg;
    for (;;) {
        MUST(kw_sem_take(&sem, KW_FOREVER) == KW_OK);
        MUST(place == 6u && kw_trig_done(&trig) == kw_trig_frame(&trig));
        place = 0;
        sem_runs++;
    }
}

static void order(void)
{
    static const kw_trig_ent_t ent[] = {
        { NULL, &sem, 0, KW_TRIG_SEM, 0, 0 }, { nth, (void *)1, 0, KW_TRIG_ISR, 0, 0 },
        { nth, (void *)3, 0, KW_TRIG_SOFT, 0, 0 }, { nth, (void *)4, 0, KW_TRIG_SOFT, 0, 0 },
    };
    static const kw_trig_ent_t e_isr = { nth, (void *)0, 0, KW_TRIG_ISR, KW_TRIG_F_FIRST, 0 },
                               e_first = { nth, (void *)2, 0, KW_TRIG_SOFT, KW_TRIG_F_FIRST, 0 },
                               e_last = { nth, (void *)5, 0, KW_TRIG_SOFT, 0, 0 };
    static const kw_trig_set_t set = { ent, 2, 2, 0 };
    static kw_trig_job_t j_isr;
    uint32_t n;

    kw_trig_job_init(&j_isr, &e_isr, 1, 0);
    kw_trig_job_init(&j_first, &e_first, 1, 0);
    kw_trig_job_init(&j_last, &e_last, 1, 0);
    MUST(kw_trig_attach(&trig, &j_last, NULL) == KW_OK && kw_trig_attach(&trig, &j_first, NULL) == KW_OK);
    MUST(kw_trig_attach(&trig, &j_isr, NULL) == KW_OK && kw_trig_set_swap(&trig, &set, NULL) == 0);
    for (n = 1; n <= ORDER_FRAMES; n++) {
        frame();
        while (sem_runs != n)
            (void)kw_thread_sleep(1);
        order_frames = n;
    }
    MUST(kw_trig_cancel(&j_isr, NULL) == KW_TRIG_REMOVED && kw_trig_cancel(&j_first, NULL) == KW_TRIG_REMOVED);
    MUST(kw_trig_cancel(&j_last, NULL) == KW_TRIG_REMOVED);
}

/* ---- frames inside the soft stage -------------------------------------- */
static void long_fn(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t n, left;

    (void)arg;
    MUST(stage_on == 0u);
    stage_on = 1;
    for (; nest != 0u; nest = nest - 1u) {
        n = kw_trig_frame(&trig);
        kw_arch_irq_pend(SOURCE_IRQ);
        for (left = 100; kw_trig_frame(&trig) == n && left != 0u; left--) { }
        MUST(kw_trig_frame(&trig) == n + 1u && kw_trig_done(&trig) == c->frame - 1u);
        nested++;
    }
    stage_on = 0;
}

static void never(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    bad(__LINE__);
}

static void late_fn(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    MUST(c->late == 1u && stage_on == 0u);
    lates++;
}

static void on_miss(const kw_trig_ctx_t *c, int reason)
{
    switch (reason) {
    case KW_TRIG_MISS_OVERRUN: MUST(stage_on == 1u && c->late == 1u); overruns++; break;
    case KW_TRIG_MISS_SET:     MUST(c->ent == NULL && c->late != 0u); sets++; break;
    case KW_TRIG_MISS_DROP:    MUST(c->job == &j_drop || (c->job == &j_late && c->late == 2u)); drops++; break;
    default:                   MUST(reason == KW_TRIG_MISS_LATE && c->job == &j_late && c->late == 1u); break;
    }
}

static void drop(void)
{
    static const kw_trig_ent_t ent[] = { { never, NULL, 0, KW_TRIG_SOFT, 0, 0 } };
    static const kw_trig_ent_t e_long = { long_fn, NULL, 0, KW_TRIG_SOFT, KW_TRIG_F_FIRST, 0 },
                               e_drop = { never, NULL, 0, KW_TRIG_SOFT, 0, 0 },
                               e_late = { late_fn, NULL, 0, KW_TRIG_SOFT, KW_TRIG_F_RUN_LATE, 0 };
    static const kw_trig_set_t set = { ent, 0, 1, 0 };
    uint32_t round, n, many;

    for (round = 0; round < DROP_ROUNDS; round++) {
        many = 1u + round % 2u;
        kw_trig_job_init(&j_long, &e_long, 0, 0);
        kw_trig_job_init(&j_drop, &e_drop, 0, 0);
        kw_trig_job_init(&j_late, &e_late, 0, 0);
        n = kw_trig_frame(&trig) + 1u;
        MUST(kw_trig_post(&trig, &j_long, n, NULL) == KW_OK && kw_trig_post(&trig, &j_drop, n, NULL) == KW_OK);
        MUST(kw_trig_post(&trig, &j_late, n, NULL) == KW_OK && kw_trig_set_swap(&trig, &set, NULL) == 0);
        nest = many;
        /* The list belongs to the first of these frames only: the second one starts with the empty list. */
        kw_arch_irq_disable(KW_DT_TRIG_SOFT_IRQ);
        kw_arch_irq_sync(KW_DT_TRIG_SOFT_IRQ);
        kw_arch_irq_pend(SOURCE_IRQ);
        while (kw_trig_frame(&trig) != n)
            (void)kw_thread_sleep(1);
        kw_arch_irq_disable(SOURCE_IRQ);                /* its handler has ended when this and the next call have */
        kw_arch_irq_sync(SOURCE_IRQ);
        MUST(kw_arch_irq_enable(SOURCE_IRQ, SOURCE_IRQ_PRIO) == KW_OK && kw_trig_done(&trig) == n - 1u);
        MUST(kw_trig_set_swap(&trig, NULL, NULL) == 1);
        MUST(kw_arch_irq_enable(KW_DT_TRIG_SOFT_IRQ, KW_DT_TRIG_SOFT_IRQ_PRIO) == KW_OK);
        MUST(kw_trig_wait(&trig, n + many, 1000) == KW_OK && kw_trig_frame(&trig) == n + many);
        MUST(j_drop.missed == 1u && j_late.missed == many - 1u && trig.n_jobs == 0u);
    }
}

/* ---- waits ------------------------------------------------------------- */
static volatile uint32_t wait_frame, spin_on, spin_off;

static void wait_main(void *arg)
{
    uint32_t n = 0, i = (uint32_t)(uintptr_t)arg;

    for (;;) {
        while (wait_frame == n)
            (void)kw_thread_sleep(1);
        n = wait_frame;
        MUST(kw_trig_wait(&trig, n, KW_FOREVER) == KW_OK && kw_trig_done(&trig) == n);
        (void)kw_atomic_add((uint32_t *)&wait_runs, 1u);
        if (i == 0u && spin_on != 0u) {                 /* the other core: this one is in the function */
            MUST(kw_trig_job_wait(&j_spin, KW_FOREVER) == KW_OK && spin_on == 2u);
            job_waits++;
            spin_on = 0;
        }
    }
}

static void waits(void)
{
    uint32_t n, runs = 0;

    for (n = 0; n < WAIT_FRAMES; n++) {
        wait_frame = kw_trig_frame(&trig) + 1u;
        while (((volatile kw_trig_t *)&trig)->evt.nwait != 2u)
            (void)kw_thread_sleep(1);
        frame();
        runs += 2u;
        while (wait_runs != runs)
            (void)kw_thread_sleep(1);
    }
}

#if KW_CFG_NUM_CORES > 1
/* A thread on the other core waits for a function of the soft stage. */
static void spin_fn(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    MUST(kw_trig_job_wait(&j_spin, KW_FOREVER) == KW_EISR);
    spin_on = 1;
    while (((volatile kw_trig_t *)&trig)->evt.nwait == 0u) { }
    spin_on = 2;
}

static void job_wait(void)
{
    static const kw_trig_ent_t e = { spin_fn, NULL, 0, KW_TRIG_SOFT, 0, 0 };
    uint32_t i;

    MUST(kw_thread_set_affinity(kw_thread_self(), 1u << (KW_CFG_IRQ_CORE ^ 1u)) == KW_OK);
    for (i = 0; i < 20u; i++) {
        uint32_t n = kw_trig_frame(&trig) + 1u, from;

        kw_trig_job_init(&j_spin, &e, 1, 0);
        spin_on = 0;
        MUST(kw_trig_attach(&trig, &j_spin, NULL) == KW_OK && kw_trig_job_wait(&j_spin, KW_NO_WAIT) == KW_OK);
        kw_arch_irq_pend(SOURCE_IRQ);
        while (spin_on == 0u) { }
        MUST(kw_trig_job_wait(&j_spin, KW_NO_WAIT) == KW_EAGAIN || spin_on == 2u);
        if (kw_trig_cancel(&j_spin, &from) == KW_TRIG_RUNNING)
            MUST(from == n + 1u);
        MUST(kw_trig_job_wait(&j_spin, KW_FOREVER) == KW_OK && spin_on == 2u && j_spin.trig == NULL);
        MUST(kw_trig_wait(&trig, n, 1000) == KW_OK);
        job_waits++;
    }
    MUST(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
}
#endif

/* ---- the tick ---------------------------------------------------------- */
#ifndef __ARM_ARCH_6M__                 /* it has no cycle counter to compare the ticks with */
/* Takes 3/10 to 9/10 of a tick, and starts anywhere between two ticks: many keep one waiting, none two. */
KW_USED volatile uint32_t tick_frames, ticks_seen, ticks_real, ticks_held;
static uint32_t first_cycles, first_tick;
#define TICK_WAITS ((*(volatile uint32_t *)0xE000ED04u >> 26) & 1u)     /* ICSR.PENDSTSET */
static void spin_tick(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t t = cycles_now(), n = TICK_CYCLES / 10u * (3u + c->frame % 7u);

    (void)arg;
    if (tick_frames == 0u) {
        first_cycles = t;
        first_tick = kw_tick_get();
    }
    ticks_seen = kw_tick_get() - first_tick;
    ticks_real = (t - first_cycles) / TICK_CYCLES;
    MUST(ticks_seen - ticks_real + 1u <= 2u);           /* one more, the same, or one that is still waiting */
    tick_frames++;
    while (cycles_now() - t < n) { }
    ticks_held += TICK_WAITS;
}

static void ticks(void)
{
    static const kw_trig_ent_t ent[] = { { spin_tick, NULL, 0, KW_TRIG_SOFT, 0, 0 } };
    static const kw_trig_set_t set = { ent, 0, 1, 0 };
    uint32_t n, t;

    MUST(kw_thread_set_affinity(kw_thread_self(), 1u << KW_CFG_IRQ_CORE) == KW_OK);     /* cycles_now() */
    MUST(kw_trig_set_swap(&trig, &set, NULL) == 0);
    for (n = 0; n < TICK_FRAMES; n++) {
        (void)kw_thread_sleep(1);                       /* the tick gets its turn between two frames, as with any real source */
        for (t = cycles_now(); cycles_now() - t < TICK_CYCLES / 11u * (n % 10u);) { }
        frame();
    }
    MUST(kw_trig_set_swap(&trig, NULL, NULL) == 0 && tick_frames == TICK_FRAMES && ticks_held > TICK_FRAMES / 4u);
}

#endif

static void run(void *arg)
{
    (void)arg;
    clock_on();
    MUST(kw_arch_irq_enable(SOURCE_IRQ, SOURCE_IRQ_PRIO) == KW_OK);
    order();
    drop();
    waits();
#if KW_CFG_NUM_CORES > 1
    job_wait();
#endif
#ifndef __ARM_ARCH_6M__
    ticks();
#endif
    kw_arch_irq_disable(SOURCE_IRQ);
    kw_arch_irq_sync(SOURCE_IRQ);
    MUST(trig.stage == 0u && kw_trig_destroy(&trig) == KW_OK);
    finish(0);
}

int main(void)
{
    static const kw_trig_cfg_t cfg = { .on_miss = on_miss, .max_hard = 4, .max_soft = 4, .max_jobs = 8 };
    uint32_t i;

    kw_kernel_init();
    kw_sem_init(&sem, 0, 1);
    MUST(kw_trig_init(&trig, &cfg) == KW_OK);
    (void)kw_thread_create(&t_sem, "sem", sem_main, NULL, s_sem, sizeof(s_sem), 1, 1u << KW_CFG_IRQ_CORE);
    for (i = 0; i < 2u; i++)
        (void)kw_thread_create(&t_wait[i], "wait", wait_main, (void *)(uintptr_t)i, s_wait[i], sizeof(s_wait[i]), (uint8_t)(3u + i),
                               KW_AFFINITY_ANY);
    (void)kw_thread_create(&t_main, "main", run, NULL, s_main, sizeof(s_main), 8, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

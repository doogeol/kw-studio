/* kw-rtos port: host simulation (POSIX threads). See include/kw_arch_cpu.h. */
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "kw_internal.h"

struct sim_ctx {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int run;                    /* latched "you may run" signal */
    kw_thread_t *t;
};

static __thread struct sim_ctx *tls_ctx;    /* kw thread this pthread backs */
static __thread int tls_irq_off;
static __thread int tls_isr_core = -1;
static __thread int tls_boot_core = -1;

static uint8_t pend[KW_CFG_NUM_CORES];      /* PendSV pending, per core */
static uint8_t ipi_line[KW_CFG_NUM_CORES];  /* IPI interrupt line, per core */
static uint32_t sim_ncores;

/* Virtual hardware for tickless mode. */
static uint64_t sim_clock;                  /* shared tick counter */
static uint64_t sim_alarm = ~(uint64_t)0;   /* one-shot alarm, in ticks */
#if KW_CFG_TICKLESS
static uint8_t tick_stopped[KW_CFG_NUM_CORES];  /* core is idle: no periodic tick */
#endif
static uint64_t sim_boot_us;

static uint64_t host_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

uint32_t kw_arch_cycles_local(void) { return (uint32_t)host_us(); }
uint64_t kw_arch_time_us(void) { return host_us() - sim_boot_us; }
uint64_t kw_arch_clock_ticks(void) { return __atomic_load_n(&sim_clock, __ATOMIC_SEQ_CST); }
void kw_arch_alarm_set(uint64_t tick) { __atomic_store_n(&sim_alarm, tick, __ATOMIC_SEQ_CST); }
void kw_arch_clock_skip(uint32_t ticks) { (void)__atomic_add_fetch(&sim_clock, ticks, __ATOMIC_SEQ_CST); }

static struct sim_ctx *ctx_new(kw_thread_t *t)
{
    struct sim_ctx *c = (struct sim_ctx *)calloc(1, sizeof(*c));
    if (!c)
        abort();
    pthread_mutex_init(&c->mu, NULL);
    pthread_cond_init(&c->cv, NULL);
    c->t = t;
    return c;
}

static void ctx_signal(struct sim_ctx *c)
{
    pthread_mutex_lock(&c->mu);
    c->run = 1;
    pthread_cond_signal(&c->cv);
    pthread_mutex_unlock(&c->mu);
}

static void ctx_wait(struct sim_ctx *c)
{
    pthread_mutex_lock(&c->mu);
    while (!c->run)
        pthread_cond_wait(&c->cv, &c->mu);
    c->run = 0;
    pthread_mutex_unlock(&c->mu);
}

uint32_t kw_arch_core_id(void)
{
    if (tls_isr_core >= 0)
        return (uint32_t)tls_isr_core;
    if (tls_ctx)
        return tls_ctx->t->cpu;
    if (tls_boot_core >= 0)
        return (uint32_t)tls_boot_core;
    return 0;                   /* host thread outside the simulation */
}

int kw_arch_in_isr(void) { return tls_isr_core >= 0; }

kw_key_t kw_arch_irq_save(void)
{
    kw_key_t key = tls_irq_off;
    tls_irq_off = 1;
    return key;
}

/* Interrupts were just unmasked on the core this thread runs on: take the
 * pending IPI interrupt, then the pending context switch (PendSV), like the
 * hardware would. Runs in the thread that occupies the core. */
static void take_pending_switch(void)
{
    struct sim_ctx *me = tls_ctx;

    for (;;) {
        struct sim_ctx *next;
        uint32_t core = me->t->cpu;

        if (__atomic_exchange_n(&ipi_line[core], 0, __ATOMIC_ACQ_REL)) {
            tls_irq_off = 1;
            tls_isr_core = (int)core;
            kw_ipi_isr();
            tls_isr_core = -1;
            tls_irq_off = 0;
        }
        if (!__atomic_exchange_n(&pend[core], 0, __ATOMIC_ACQ_REL))
            return;
        tls_irq_off = 1;        /* the handler itself is not preemptible */
        next = (struct sim_ctx *)kw_sched_swap(me);
        tls_irq_off = 0;
        if (next != me) {
            ctx_signal(next);
            ctx_wait(me);       /* resumes here, possibly on another core */
        }
    }
}

void kw_arch_irq_restore(kw_key_t key)
{
    tls_irq_off = key;
    if (!key && tls_isr_core < 0 && tls_ctx)
        take_pending_switch();
}

void kw_arch_pend_switch(void)
{
    __atomic_store_n(&pend[kw_arch_core_id()], 1, __ATOMIC_RELEASE);
}

void kw_arch_ipi(uint32_t core)
{
    __atomic_store_n(&ipi_line[core], 1, __ATOMIC_RELEASE);
}

void kw_arch_cpu_relax(void) { sched_yield(); }
void kw_arch_busy_wait(uint32_t usec) { usleep(usec); }

void kw_arch_idle(void)
{
#if KW_CFG_TICKLESS
    /* Like the hardware port: an idle core stops its periodic tick and
     * sleeps until an interrupt (IPI, alarm) arrives. */
    uint32_t core = tls_ctx->t->cpu;
    __atomic_store_n(&tick_stopped[core], 1, __ATOMIC_SEQ_CST);
    usleep(100);
    __atomic_store_n(&tick_stopped[core], 0, __ATOMIC_SEQ_CST);
#else
    usleep(100);
#endif
    kw_arch_irq_restore(kw_arch_irq_save());
}

static void *thread_main(void *arg)
{
    struct sim_ctx *c = (struct sim_ctx *)arg;
    tls_ctx = c;
    ctx_wait(c);                /* until first scheduled */
    kw_thread_trampoline(c->t);
    return NULL;
}

void *kw_arch_stack_init(kw_thread_t *t, void *stack_top)
{
    struct sim_ctx *c = ctx_new(t);
    pthread_t pt;
    (void)stack_top;
    if (pthread_create(&pt, NULL, thread_main, c) != 0)
        abort();
    pthread_detach(pt);
    return c;
}

void kw_arch_start(kw_thread_t *idle)
{
    tls_ctx = ctx_new(idle);
    idle->sp = tls_ctx;
    tls_irq_off = 0;
    kw_idle_loop();
}

/* ---- simulation control ------------------------------------------------ */
static void *core_main(void *arg)
{
    tls_boot_core = (int)(intptr_t)arg;
    kw_kernel_start();
    return NULL;
}

void kw_sim_boot(uint32_t ncores)
{
    uint32_t i;
    sim_ncores = ncores;
    sim_boot_us = host_us();
    for (i = 0; i < ncores; i++) {
        pthread_t pt;
        if (pthread_create(&pt, NULL, core_main, (void *)(intptr_t)i) != 0)
            abort();
        pthread_detach(pt);
    }
    /* Wait until every core is online. */
    for (;;) {
        uint32_t n = 0;
        kw_key_t key = kw_lock();
        for (i = 0; i < ncores; i++)
            n += kw_cpus[i].online;
        kw_unlock(key);
        if (n == ncores)
            break;
        usleep(100);
    }
}

void kw_sim_isr(uint32_t core, void (*fn)(void *), void *arg)
{
    int saved = tls_isr_core;
    tls_isr_core = (int)core;
    fn(arg);
    tls_isr_core = saved;
}

static void tick_fn(void *arg)
{
    (void)arg;
    kw_tick_isr();
}

#if KW_CFG_TICKLESS
static void alarm_fn(void *arg)
{
    (void)arg;
    kw_alarm_isr();
}
#endif

void kw_sim_tick(void)
{
    uint32_t i;
#if KW_CFG_TICKLESS
    uint64_t now = __atomic_add_fetch(&sim_clock, 1, __ATOMIC_SEQ_CST);
    /* One-shot alarm: fires once, on core 0, even if every core sleeps. */
    if (__atomic_load_n(&sim_alarm, __ATOMIC_SEQ_CST) <= now) {
        __atomic_store_n(&sim_alarm, ~(uint64_t)0, __ATOMIC_SEQ_CST);
        kw_sim_isr(0, alarm_fn, NULL);
    }
    for (i = 0; i < sim_ncores; i++)
        if (!__atomic_load_n(&tick_stopped[i], __ATOMIC_SEQ_CST))
            kw_sim_isr(i, tick_fn, NULL);
#else
    for (i = 0; i < sim_ncores; i++)
        kw_sim_isr(i, tick_fn, NULL);
#endif
}

static void *ticker_main(void *arg)
{
    uint32_t usec = (uint32_t)(uintptr_t)arg;
    for (;;) {
        usleep(usec);
        kw_sim_tick();
    }
    return NULL;
}

void kw_sim_start_ticker(uint32_t usec)
{
    pthread_t pt;
    if (pthread_create(&pt, NULL, ticker_main, (void *)(uintptr_t)usec) != 0)
        abort();
    pthread_detach(pt);
}

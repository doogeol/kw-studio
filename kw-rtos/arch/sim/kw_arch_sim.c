/* kw-rtos port: host simulation (POSIX threads). See include/kw_arch_cpu.h and include/kw_sim.h. */
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "kw_internal.h"
#if KW_CFG_LOG_LEVEL > 0 && KW_CFG_TICKLESS
#include <kw/log.h>
#endif
#include "kw_sim.h"
#include "kw_sim_bus.h"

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

void kw_sim_die(const char *why)
{
    fprintf(stderr, "kw_sim: %s\n", why);
    abort();
}

/* ---- model of the hardware lock cell ----------------------------------------------------------- */
static uint32_t lock_cell;                  /* 0: free, else core + 1 of the owner */

int kw_sim_synclock_try(uint32_t cell, uint32_t core)
{
    uint32_t id = core + 1u, free_ = 0u;

    if (cell != 0u || __atomic_load_n(&lock_cell, __ATOMIC_SEQ_CST) == id)
        kw_sim_die("synclock: no such cell, or taken twice by one core");   /* a missing interrupt mask */
#if KW_CFG_SIM_SYNCLOCK_STYLE == 1              /* a read claims the cell if it is free */
    return __atomic_compare_exchange_n(&lock_cell, &free_, id, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
#else                                           /* write the own id (kept only if free), read it back */
    (void)__atomic_compare_exchange_n(&lock_cell, &free_, id, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return __atomic_load_n(&lock_cell, __ATOMIC_SEQ_CST) == id;
#endif
}

void kw_sim_synclock_release(uint32_t cell, uint32_t core)
{
    if (cell != 0u || __atomic_exchange_n(&lock_cell, 0u, __ATOMIC_SEQ_CST) != core + 1u)
        kw_sim_die("synclock: released by a core that does not own it");
}

static uint8_t pend[KW_CFG_NUM_CORES];      /* PendSV pending, per core */
static uint8_t ipi_line[KW_CFG_NUM_CORES];  /* IPI interrupt line, per core */
static uint32_t sim_ncores;

/* The interrupt token of a core: 1 while the core has its interrupts masked or runs a handler. Held
 * by the host thread that executes masked code or a handler "on" the core; a context switch passes
 * it on to the incoming thread. */
static uint8_t irq_tok[KW_CFG_NUM_CORES];

void kw_arch_cpu_relax(void) { sched_yield(); }

static void tok_acquire(uint32_t core)
{
    (void)core;
#ifndef KW_SIM_NO_TOKEN                         /* negative control of the test suite */
    while (__atomic_exchange_n(&irq_tok[core], 1, __ATOMIC_ACQUIRE))
        kw_arch_cpu_relax();
#endif
}

static void tok_release(uint32_t core) { __atomic_store_n(&irq_tok[core], 0, __ATOMIC_RELEASE); }

/* Virtual hardware for tickless mode: the clock of the SoC (soc/sim/kw_soc.h), or this one. */
#if KW_CFG_TICKLESS && defined(KW_SOC_HAS_SHARED_COUNTER)
#define CLOCK_FROM_SOC 1
#else
#define CLOCK_FROM_SOC 0
static uint64_t sim_clock;                  /* shared tick counter */
static uint64_t sim_alarm = ~(uint64_t)0;   /* one-shot alarm, in ticks */
#endif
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
#if CLOCK_FROM_SOC
uint64_t kw_arch_clock_ticks(void) { return kw_soc_clock_ticks(); }
void kw_arch_alarm_set(uint64_t tick) { kw_soc_alarm_set(tick); }
void kw_arch_clock_skip(uint32_t ticks)     /* the counter follows the time of the bus */
{
    while (ticks != 0u) {
        uint32_t n = ticks < 1000u ? ticks : 1000u;

        kw_sim_time_advance(n * (1000000u / KW_CFG_TICK_HZ));
        ticks -= n;
    }
}
#else
uint64_t kw_arch_clock_ticks(void) { return __atomic_load_n(&sim_clock, __ATOMIC_SEQ_CST); }
void kw_arch_alarm_set(uint64_t tick) { __atomic_store_n(&sim_alarm, tick, __ATOMIC_SEQ_CST); }
void kw_arch_clock_skip(uint32_t ticks) { (void)__atomic_add_fetch(&sim_clock, ticks, __ATOMIC_SEQ_CST); }
#endif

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

uint32_t kw_sim_core(void)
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

/* ---- interrupt lines: the register bus is the controller (kw_sim_bus.c), this port takes them ---- */
KW_USED __attribute__((weak)) void kw_irq_dispatch(uint32_t line) { kw_arch_irq_disable(line); }

static void line_poll(void)                     /* the bus: "a line may be pending now" */
{
    if (tls_ctx && !tls_irq_off && tls_isr_core < 0 && tls_ctx->t->cpu == KW_CFG_IRQ_CORE)
        kw_arch_irq_restore(kw_arch_irq_save());        /* this thread occupies the interrupt core, unmasked */
}

static void deliver_lines(void *arg)            /* handler context of core KW_CFG_IRQ_CORE */
{
    int line;
    (void)arg;
    while ((line = kw_sim_irq_next()) >= 0)
        kw_irq_dispatch((uint32_t)line);
}

/* ---- masking and switching ------------------------------------------------------------------- */
kw_key_t kw_arch_irq_save(void)
{
    kw_key_t key = (kw_key_t)tls_irq_off;
    if (!key) {
        tok_acquire(kw_sim_core());             /* waits while a handler of this core runs */
        tls_irq_off = 1;
    }
    return key;
}

/* The thread that occupies a core is about to unmask and holds the core's token: take what is
 * pending like the hardware would, most urgent first: device lines, IPI, context switch. */
static void take_pending(void)
{
    struct sim_ctx *me = tls_ctx;

    for (;;) {
        struct sim_ctx *next;
        uint32_t core = me->t->cpu;

        tls_isr_core = (int)core;               /* handler context, the switch handler included: the */
        if (core == KW_CFG_IRQ_CORE)            /* core number must not follow t->cpu in there */
            deliver_lines(NULL);
        if (__atomic_exchange_n(&ipi_line[core], 0, __ATOMIC_ACQ_REL)) {
            kw_arch_mb();                       /* acknowledged; only then look at what was asked */
            kw_ipi_isr();
        }
        if (!__atomic_exchange_n(&pend[core], 0, __ATOMIC_ACQ_REL)) {
            tls_isr_core = -1;
            return;
        }
        next = (struct sim_ctx *)kw_sched_swap(me);
        tls_isr_core = -1;
        if (next != me) {
            ctx_signal(next);                   /* the core and its token are the next thread's now */
            ctx_wait(me);                       /* resumes with the token of the core it resumes on */
        }
    }
}

void kw_arch_irq_restore(kw_key_t key)
{
    if (key || tls_isr_core >= 0)
        return;                                 /* still masked: nested, or inside a handler */
    if (!tls_irq_off) {                         /* unmask while not masked: only a poll point */
        tok_acquire(kw_sim_core());
        tls_irq_off = 1;
    }
    if (tls_ctx)
        take_pending();                         /* may return on another core */
    tls_irq_off = 0;
    tok_release(kw_sim_core());
}

void kw_arch_pend_switch(void) { __atomic_store_n(&pend[kw_sim_core()], 1, __ATOMIC_RELEASE); }
#if KW_CFG_NUM_CORES > 1
void kw_arch_ipi(uint32_t core) { __atomic_store_n(&ipi_line[core], 1, __ATOMIC_RELEASE); }
#endif

__attribute__((weak)) void kw_arch_code_sync(const void *addr, uint32_t len) { (void)addr; (void)len; }

__attribute__((weak)) void kw_arch_reset(void)
{
    printf("kw_arch_reset(): the simulated chip was reset\n");
    fflush(stdout);
    abort();
}

void kw_arch_idle(void)
{
#if KW_CFG_TICKLESS
    /* Like the hardware port: an idle core stops its periodic tick and
     * sleeps until an interrupt (IPI, alarm) arrives. */
    uint32_t core = tls_ctx->t->cpu;
#if KW_CFG_LOG_LEVEL > 0
    kw_log_kick();              /* before the tick stops, as in the ports */
#endif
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
    tls_irq_off = 1;            /* born in the switch handler of its core, holding the token */
    kw_arch_irq_restore(0);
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
    kw_arch_irq_restore(0);     /* masked since kw_kernel_start() */
    kw_idle_loop();
    abort();
}

/* ---- simulation control ------------------------------------------------ */
static void *core_main(void *arg)
{
    tls_boot_core = (int)(intptr_t)arg;
    kw_kernel_start();
    return NULL;
}

static void core_start(uint32_t core)           /* once per core, whoever asks */
{
    static uint32_t started;
    pthread_t pt;

    if (started & (1u << core))
        return;
    started |= 1u << core;
    if (pthread_create(&pt, NULL, core_main, (void *)(intptr_t)core) != 0)
        abort();
    pthread_detach(pt);
}

#if KW_CFG_NUM_CORES > 1
uint32_t kw_arch_start_secondaries(void)
{
    uint32_t i;

    for (i = 1; i < KW_CFG_NUM_CORES; i++)
        core_start(i);
    return KW_CORE_MASK_ALL;
}
#endif

void kw_sim_boot(uint32_t ncores)
{
    uint32_t i;
    sim_ncores = ncores;
    sim_boot_us = host_us();
    for (i = 0; i < ncores; i++)
        core_start(i);
    /* Wait until every core is online. */
    for (;;) {
        uint32_t n = 0;
        kw_key_t key = kw_lock();
        for (i = 0; i < ncores; i++)
            n += kw_cpu_ptr(i)->online;
        kw_unlock(key);
        if (n == ncores)
            break;
        usleep(100);
    }
}

void kw_sim_isr(uint32_t core, void (*fn)(void *), void *arg)
{
    int saved = tls_isr_core, saved_off = tls_irq_off;
    int own = saved_off && kw_sim_core() == core;       /* masked on that core already: nests */

    if (saved_off && !own)
        kw_sim_die("kw_sim_isr() for another core with interrupts masked");
    if (!own)
        tok_acquire(core);
    tls_isr_core = (int)core;
    tls_irq_off = 1;
    fn(arg);
    tls_isr_core = saved;
    tls_irq_off = saved_off;
    if (!own)
        tok_release(core);
}

static void tick_fn(void *arg)
{
    (void)arg;
    kw_tick_isr();
}

#if KW_CFG_TICKLESS && !CLOCK_FROM_SOC
static void alarm_fn(void *arg)
{
    (void)arg;
    kw_alarm_isr();
}
#endif

void kw_sim_tick(void)
{
    uint32_t i;

    kw_sim_bus_set_irq_poll(line_poll);         /* every time: kw_sim_bus_reset() forgets it */
    kw_sim_time_advance(1000000u / KW_CFG_TICK_HZ);
#if KW_CFG_TICKLESS
#if !CLOCK_FROM_SOC
    uint64_t now = __atomic_add_fetch(&sim_clock, 1, __ATOMIC_SEQ_CST);
    /* One-shot alarm: fires once, on core 0, even if every core sleeps. */
    {
        uint64_t due = __atomic_load_n(&sim_alarm, __ATOMIC_SEQ_CST);
        if (due <= now && __atomic_compare_exchange_n(&sim_alarm, &due, ~(uint64_t)0, 0,
                                                      __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
            kw_sim_isr(0, alarm_fn, NULL);
    }
#endif
    for (i = 0; i < sim_ncores; i++)
        if (!__atomic_load_n(&tick_stopped[i], __ATOMIC_SEQ_CST))
            kw_sim_isr(i, tick_fn, NULL);
#else
    for (i = 0; i < sim_ncores && !KW_CFG_TICK_FROM_SYSTIMER; i++)      /* else it is one of the lines below */
        kw_sim_isr(i, tick_fn, NULL);
#endif
    if (KW_CFG_IRQ_CORE < sim_ncores)
        kw_sim_isr(KW_CFG_IRQ_CORE, deliver_lines, NULL);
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

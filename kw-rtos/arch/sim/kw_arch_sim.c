/* kw-rtos port: host simulation (POSIX threads). See include/kw_arch_cpu.h and include/kw_sim.h.
 * kw-rtos의 호스트 시뮬레이션 포트다(POSIX 스레드). include/kw_arch_cpu.h와 include/kw_sim.h를 참고한다. */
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
    int run;                    /* latched "you may run" signal / 실행 가능 신호를 받을 때까지 유지한다. */
    kw_thread_t *t;
};

static __thread struct sim_ctx *tls_ctx;    /* kw thread this pthread backs / 이 pthread가 담당하는 kw 스레드 */
static __thread int tls_irq_off;
static __thread int tls_isr_core = -1;
static __thread int tls_boot_core = -1;

void kw_sim_die(const char *why)
{
    fprintf(stderr, "kw_sim: %s\n", why);
    abort();
}

/* ---- model of the hardware lock cell -----------------------------------------------------------
 * 하드웨어 잠금 셀 모델 */
static uint32_t lock_cell;                  /* 0: free, else core + 1 of the owner
                                             * 0이면 비어 있고 아니면 소유자의 코어 번호 + 1이다. */

int kw_sim_synclock_try(uint32_t cell, uint32_t core)
{
    uint32_t id = core + 1u, free_ = 0u;

    if (cell != 0u || __atomic_load_n(&lock_cell, __ATOMIC_SEQ_CST) == id)
        kw_sim_die("synclock: no such cell, or taken twice by one core");   /* a missing interrupt mask
             * 인터럽트 마스킹이 빠졌다. */
#if KW_CFG_SIM_SYNCLOCK_STYLE == 1              /* a read claims the cell if it is free / 셀이 비어 있으면 읽는 쪽이 차지한다. */
    return __atomic_compare_exchange_n(&lock_cell, &free_, id, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
#else                                           /* write the own id (kept only if free), read it back
                                                 * 자기 ID를 쓰고 다시 읽는다. 비어 있을 때만 기록된다. */
    (void)__atomic_compare_exchange_n(&lock_cell, &free_, id, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return __atomic_load_n(&lock_cell, __ATOMIC_SEQ_CST) == id;
#endif
}

void kw_sim_synclock_release(uint32_t cell, uint32_t core)
{
    if (cell != 0u || __atomic_exchange_n(&lock_cell, 0u, __ATOMIC_SEQ_CST) != core + 1u)
        kw_sim_die("synclock: released by a core that does not own it");
}

static uint8_t pend[KW_CFG_NUM_CORES];      /* PendSV pending, per core / 코어별 PendSV 대기 상태 */
static uint8_t ipi_line[KW_CFG_NUM_CORES];  /* IPI interrupt line, per core / 코어별 IPI 인터럽트 라인 */
static uint32_t sim_ncores;

/* The interrupt token of a core: 1 while the core has its interrupts masked or runs a handler. Held
 * by the host thread that executes masked code or a handler "on" the core; a context switch passes
 * it on to the incoming thread.
 * 코어의 인터럽트 토큰은 인터럽트를 마스킹했거나 핸들러를 실행하는 동안 1이다. 해당 코어에서 마스킹된 코드나 핸들러를 실행하는
 * 호스트 스레드가 보유하며 문맥 전환 때 새로 들어오는 스레드에 넘긴다. */
static uint8_t irq_tok[KW_CFG_NUM_CORES];

void kw_arch_cpu_relax(void) { sched_yield(); }

static void tok_acquire(uint32_t core)
{
    (void)core;
#ifndef KW_SIM_NO_TOKEN                         /* negative control of the test suite / 테스트 모음의 음성 대조군 */
    while (__atomic_exchange_n(&irq_tok[core], 1, __ATOMIC_ACQUIRE))
        kw_arch_cpu_relax();
#endif
}

static void tok_release(uint32_t core) { __atomic_store_n(&irq_tok[core], 0, __ATOMIC_RELEASE); }

/* Virtual hardware for tickless mode: the clock of the SoC (soc/sim/kw_soc.h), or this one.
 * 틱리스 모드의 가상 하드웨어다. SoC 시계(soc/sim/kw_soc.h) 또는 이 시계를 쓴다. */
#if KW_CFG_TICKLESS && defined(KW_SOC_HAS_SHARED_COUNTER)
#define CLOCK_FROM_SOC 1
#else
#define CLOCK_FROM_SOC 0
static uint64_t sim_clock;                  /* shared tick counter / 공유 틱 카운터 */
static uint64_t sim_alarm = ~(uint64_t)0;   /* one-shot alarm, in ticks / 틱 단위 일회성 알람 */
#endif
#if KW_CFG_TICKLESS
static uint8_t tick_stopped[KW_CFG_NUM_CORES];  /* core is idle: no periodic tick / 코어가 유휴 상태라 주기적인 틱이 없다. */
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
void kw_arch_clock_skip(uint32_t ticks)     /* the counter follows the time of the bus / 카운터가 버스 시간을 따른다. */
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
    return 0;                   /* host thread outside the simulation / 시뮬레이션 외부의 호스트 스레드 */
}

int kw_arch_in_isr(void) { return tls_isr_core >= 0; }

/* ---- interrupt lines: the register bus is the controller (kw_sim_bus.c), this port takes them ----
 * 인터럽트 라인의 컨트롤러는 레지스터 버스(kw_sim_bus.c)이며 이 포트가 인터럽트를 받는다. */
KW_USED __attribute__((weak)) void kw_irq_dispatch(uint32_t line) { kw_arch_irq_disable(line); }

static void line_poll(void)                     /* the bus: "a line may be pending now" / 버스가 인터럽트 대기 가능성을 알린다. */
{
    if (tls_ctx && !tls_irq_off && tls_isr_core < 0 && tls_ctx->t->cpu == KW_CFG_IRQ_CORE)
        kw_arch_irq_restore(kw_arch_irq_save());        /* this thread occupies the interrupt core, unmasked
                                                         * 이 스레드가 인터럽트 코어를 사용 중이며 마스킹하지 않았다. */
}

static void deliver_lines(void *arg)            /* handler context of core KW_CFG_IRQ_CORE / KW_CFG_IRQ_CORE 코어의 핸들러 문맥 */
{
    int line;
    (void)arg;
    while ((line = kw_sim_irq_next()) >= 0)
        kw_irq_dispatch((uint32_t)line);
}

/* ---- masking and switching -------------------------------------------------------------------
 * 마스킹과 전환 */
kw_key_t kw_arch_irq_save(void)
{
    kw_key_t key = (kw_key_t)tls_irq_off;
    if (!key) {
        tok_acquire(kw_sim_core());             /* waits while a handler of this core runs
                                                 * 이 코어의 핸들러가 실행 중인 동안 기다린다. */
        tls_irq_off = 1;
    }
    return key;
}

/* The thread that occupies a core is about to unmask and holds the core's token: take what is
 * pending like the hardware would, most urgent first: device lines, IPI, context switch.
 * 코어를 차지한 스레드가 코어 토큰을 잡고 마스킹을 풀려 한다. 하드웨어처럼 대기 중인 요청을 긴급한 순서대로 장치 라인, IPI,
 * 문맥 전환 순으로 처리한다. */
static void take_pending(void)
{
    struct sim_ctx *me = tls_ctx;

    for (;;) {
        struct sim_ctx *next;
        uint32_t core = me->t->cpu;

        tls_isr_core = (int)core;               /* handler context, the switch handler included: the
                                                 * 전환 핸들러를 포함한 핸들러 문맥에서는 */
        if (core == KW_CFG_IRQ_CORE)            /* core number must not follow t->cpu in there
                                                 * 코어 번호가 t->cpu를 따라 바뀌면 안 된다. */
            deliver_lines(NULL);
        if (__atomic_exchange_n(&ipi_line[core], 0, __ATOMIC_ACQ_REL)) {
            kw_arch_mb();                       /* acknowledged; only then look at what was asked
                                                 * 수신을 확인한 뒤에만 요청 내용을 본다. */
            kw_ipi_isr();
        }
        if (!__atomic_exchange_n(&pend[core], 0, __ATOMIC_ACQ_REL)) {
            tls_isr_core = -1;
            return;
        }
        next = (struct sim_ctx *)kw_sched_swap(me);
        tls_isr_core = -1;
        if (next != me) {
            ctx_signal(next);                   /* the core and its token are the next thread's now
                                                 * 이제 코어와 토큰은 다음 스레드의 것이다. */
            ctx_wait(me);                       /* resumes with the token of the core it resumes on
                                                 * 실행을 재개한 코어의 토큰을 가진 채 재개한다. */
        }
    }
}

void kw_arch_irq_restore(kw_key_t key)
{
    if (key || tls_isr_core >= 0)
        return;                                 /* still masked: nested, or inside a handler
                                                 * 중첩됐거나 핸들러 안이라 아직 마스킹돼 있다. */
    if (!tls_irq_off) {                         /* unmask while not masked: only a poll point
                                                 * 마스킹하지 않은 상태에서 해제하면 폴링 지점 역할만 한다. */
        tok_acquire(kw_sim_core());
        tls_irq_off = 1;
    }
    if (tls_ctx)
        take_pending();                         /* may return on another core / 다른 코어에서 반환할 수 있다. */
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
     * sleeps until an interrupt (IPI, alarm) arrives.
     * 하드웨어 포트처럼 유휴 코어는 주기적인 틱을 멈추고 인터럽트(IPI, 알람)가 올 때까지 잠든다. */
    uint32_t core = tls_ctx->t->cpu;
#if KW_CFG_LOG_LEVEL > 0
    kw_log_kick();              /* before the tick stops, as in the ports / 다른 포트처럼 틱을 멈추기 전에 수행한다. */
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
    ctx_wait(c);                /* until first scheduled / 처음 스케줄될 때까지 기다린다. */
    tls_irq_off = 1;            /* born in the switch handler of its core, holding the token
                                 * 해당 코어의 전환 핸들러에서 토큰을 가진 채 시작한다. */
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
    kw_arch_irq_restore(0);     /* masked since kw_kernel_start() / kw_kernel_start()부터 마스킹돼 있다. */
    kw_idle_loop();
    abort();
}

/* ---- simulation control ------------------------------------------------
 * 시뮬레이션 제어 */
static void *core_main(void *arg)
{
    tls_boot_core = (int)(intptr_t)arg;
    kw_kernel_start();
    return NULL;
}

static void core_start(uint32_t core)           /* once per core, whoever asks / 요청자와 관계없이 코어당 한 번이다. */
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
#if KW_CFG_NUM_CORES > 1 && !KW_CFG_SMP_AUTO_MIGRATE
    if (ncores && ncores < KW_CFG_NUM_CORES)
        kw_sched_boot_mask(UINT32_MAX >> (32u - ncores));
#endif
    sim_ncores = ncores;
    sim_boot_us = host_us();
    for (i = 0; i < ncores; i++)
        core_start(i);
    /* Wait until every core is online.
     * 모든 코어가 가동될 때까지 기다린다. */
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
    int own = saved_off && kw_sim_core() == core;       /* masked on that core already: nests
                                                         * 해당 코어에서 이미 마스킹했으므로 중첩된다. */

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

    kw_sim_bus_set_irq_poll(line_poll);         /* every time: kw_sim_bus_reset() forgets it
                                                 * kw_sim_bus_reset()이 지우므로 매번 설정한다. */
    kw_sim_time_advance(1000000u / KW_CFG_TICK_HZ);
#if KW_CFG_TICKLESS
#if !CLOCK_FROM_SOC
    uint64_t now = __atomic_add_fetch(&sim_clock, 1, __ATOMIC_SEQ_CST);
    /* One-shot alarm: fires once, on core 0, even if every core sleeps.
     * 일회성 알람이다. 모든 코어가 잠들어도 코어 0에서 한 번 발생한다. */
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
    for (i = 0; i < sim_ncores && !KW_CFG_TICK_FROM_SYSTIMER; i++)      /* else it is one of the lines below
         * 그 외에는 아래 라인 중 하나다. */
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

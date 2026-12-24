/* The kernel with its time from a timer device (kw/systimer.h) instead of SysTick, as machine code: the tickless clock, or
 * the tick itself with KW_CFG_TICK_FROM_SYSTIMER. Threads on every core sleep and wait with time-outs, kernel timers wake
 * others from inside the handler of the device: what makes that handler deep. The program compares the ticks of the kernel
 * with the counter of the device. Exit code 0 = all right. Runner: tests/emu/kernel/run_systimer.py. */
#include "devicetree_generated.h"
#include "test_image.h"
#include <kw/drivers/timer.h>
#include <kw/kw_work.h>

#define N       KW_CFG_NUM_CORES
#define DEV     KW_DT_SYSTEM_TIMER
#define END     120u                    /* ticks */

/* The runner reads these. */
KW_USED volatile uint32_t started, sleeps, timeouts, timer_runs, work_runs, early, late, back;
KW_USED volatile uint32_t worst[4];      /* of the sleeps that were too long: ticks, wanted, begin, core */

static kw_thread_t tsleep[N], twait[N], tend;
static uint32_t ssleep[N][128] TEST_STACK, swait[N][128] TEST_STACK, send[128] TEST_STACK, swq[128] TEST_STACK;
static kw_timer_t timers[4];
static kw_sem_t sem, never;
static kw_mutex_t mtx;
static kw_workq_t wq;
static kw_work_t work;
static uint32_t origin;                 /* value of the counter at tick 0, up to one tick */

FATAL_ENDS_THE_RUN

static uint32_t counter_ticks(void) { return (kw_hwtimer_read(DEV) - origin) / (kw_hwtimer_get_freq(DEV) / KW_CFG_TICK_HZ); }

static void sleeper(void *arg)
{
    uint32_t n = 1u + (uint32_t)(uintptr_t)arg;

    for (;;) {
        kw_tick_t t = kw_tick_get();
        uint32_t c = counter_ticks(), d;

        (void)kw_thread_sleep(n);
        d = (uint32_t)(kw_tick_get() - t);
        early += d < n || counter_ticks() - c + 1u < n;
        if (d > n + 2u) {
            late++;
            worst[0] = d;
            worst[1] = n;
            worst[2] = (uint32_t)t;
            worst[3] = kw_core_id();
        }
        back += kw_tick_get() < t;
        sleeps++;
        n = n % 5u + 1u;
    }
}

static void waiter(void *arg)           /* time-outs, a mutex between the cores, wake-ups by the timers */
{
    (void)arg;
    for (;;) {
        (void)kw_mutex_lock(&mtx, 3);
        if (kw_sem_take(&never, 1) == KW_ETIMEOUT)
            timeouts++;
        (void)kw_mutex_unlock(&mtx);
        (void)kw_sem_take(&sem, 2);
    }
}

static void timer_fn(void *arg)
{
    (void)arg;
    timer_runs++;
    (void)kw_sem_give(&sem);
    (void)kw_work_submit(&wq, &work);
}

static void work_fn(kw_work_t *w)
{
    (void)w;
    work_runs++;
}

static void ender(void *arg)
{
    uint32_t have, want;

    (void)arg;
    (void)kw_thread_sleep_until(END);
    have = (uint32_t)kw_tick_get();
    want = counter_ticks();
    if (early != 0u || late != 0u || back != 0u)
        finish(0xE001);
    if (want - have + 1u > 2u)          /* one more or less: the first tick is not at a border of counter_ticks() */
        finish(0xE002);
    if (sleeps < 20u * N || timeouts < 10u || timer_runs < END / 2u || work_runs == 0u)
        finish(0xE003);
    finish(0);
}

int main(void)
{
    uint32_t c;

    kw_kernel_init();
    if (kw_dev_init(0) != 0)
        finish(0xE000);
    kw_sem_init(&sem, 0, 0);
    kw_sem_init(&never, 0, 0);
    kw_mutex_init(&mtx);
    kw_work_init(&work, work_fn);
    (void)kw_workq_start(&wq, "wq", swq, sizeof(swq), 4, KW_AFFINITY_ANY);
    for (c = 0; c < 4u; c++) {
        kw_timer_init(&timers[c], timer_fn, NULL);
        (void)kw_timer_start(&timers[c], 2u * c + 3u, 2u * c + 3u);
    }
#if N > 1
    started = kw_arch_start_secondaries();
#else
    started = 1;
#endif
    for (c = 0; c < N; c++) {
        (void)kw_thread_create(&tsleep[c], "sleep", sleeper, (void *)(uintptr_t)c, ssleep[c], sizeof(ssleep[c]), 5, 1u << c);
        (void)kw_thread_create(&twait[c], "wait", waiter, NULL, swait[c], sizeof(swait[c]), 6, 1u << c);
    }
    (void)kw_thread_create(&tend, "end", ender, NULL, send, sizeof(send), 3, KW_AFFINITY_ANY);
    origin = kw_hwtimer_read(DEV);
    kw_kernel_start();
    return 0;
}

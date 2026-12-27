/* The kernel with its time from a timer device (kw/systimer.h) instead of SysTick, as machine code: the tickless clock, or
 * the tick itself with KW_CFG_TICK_FROM_SYSTIMER. Threads on every core sleep and wait with time-outs, kernel timers wake
 * others from inside the handler of the device: what makes that handler deep. The program compares the ticks of the kernel
 * with the counter of the device. Exit code 0 = all right. Runner: tests/emu/kernel/run_systimer.py.
 * SysTick 대신 타이머 장치(kw/systimer.h)로 시간을 얻는 커널을 기계어로 실행한다. 틱리스 클록 또는 KW_CFG_TICK_FROM_SYSTIMER를
 * 사용한 틱 자체를 시험한다. 모든 코어의 스레드가 잠들거나 제한 시간을 두고 기다린다. 커널 타이머가 장치 핸들러 안에서 다른
 * 스레드를 깨워 핸들러의 호출 깊이가 커진다. 프로그램은 커널 틱과 장치 카운터를 비교한다. 종료 코드 0이면 정상이다. 실행기는
 * tests/emu/kernel/run_systimer.py다. */
#include "devicetree_generated.h"
#include "test_image.h"
#include <kw/drivers/timer.h>
#include <kw/kw_work.h>

#define N       KW_CFG_NUM_CORES
#define DEV     KW_DT_SYSTEM_TIMER
#define END     120u                    /* ticks / tick 수 */

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t started, sleeps, timeouts, timer_runs, work_runs, early, late, back;
KW_USED volatile uint32_t worst[4];      /* of the sleeps that were too long: ticks, wanted, begin, core
                                          * 너무 오래 잔 경우의 실제 틱 수, 요청한 틱 수, 시작 시점, 코어 */

static kw_thread_t tsleep[N], twait[N], tend;
static uint32_t ssleep[N][128] TEST_STACK, swait[N][128] TEST_STACK, send[128] TEST_STACK, swq[128] TEST_STACK;
static kw_timer_t timers[4];
static kw_sem_t sem, never;
static kw_mutex_t mtx;
static kw_workq_t wq;
static kw_work_t work;
static uint32_t origin;                 /* value of the counter at tick 0, up to one tick
                                         * 틱 0에서의 카운터 값으로 최대 한 틱의 차이가 있다 */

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

static void waiter(void *arg)           /* time-outs, a mutex between the cores, wake-ups by the timers
                                         * 시간 초과, 코어 간 mutex, 타이머가 깨우는 동작 */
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
    if (want - have + 1u > 2u)          /* one more or less: the first tick is not at a border of counter_ticks()
                                         * 첫 틱이 counter_ticks()의 경계에 맞지 않아 하나 많거나 적을 수 있다 */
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

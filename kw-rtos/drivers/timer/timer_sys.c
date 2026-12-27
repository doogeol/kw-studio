/* The time base of the kernel on the timer device of /chosen/kw,system-timer: see kw/systimer.h.
 *
 * Tickless: a 32-bit counter becomes a 64-bit tick count. (base, mark) is one instant: the tick `base` began when the counter
 * was at `mark`. Whoever looks adds the whole ticks that have passed since. Writers move the pair by whole ticks, which
 * changes no sum, and an alarm is at most 2^31 counts away and moves it, too: the counter never laps an old mark.
 *
 * Lock order: kernel lock, st.lock, lock of the timer driver. The callback calls the kernel with none of them held.
 * /chosen/kw,system-timer 장치를 쓰는 커널의 시간 기준이다(kw/systimer.h). 틱리스 모드에서는 32비트 카운터를 64비트 틱 수로
 * 바꾼다. (base, mark)는 한 시점이다. 카운터가 `mark`일 때 틱 `base`가 시작했다. 읽는 쪽은 그 뒤 온전히 지난 틱 수를 더한다.
 * 쓰는 쪽은 이 쌍을 틱 단위로 함께 옮겨 합을 유지한다. 알람도 최대 2^31카운트 안에 울려 쌍을 옮기므로 카운터가 이전 mark를 한
 * 바퀴 돌아 지나치지 않는다. 락은 커널 락, st.lock, 타이머 드라이버 락 순서로 잡는다. 콜백은 셋을 모두 놓고 커널을 호출한다. */
#include "devicetree_generated.h"

#ifdef KW_DT_SYSTEM_TIMER
#include <kw/drivers/timer.h>
#include <kw/drv_os.h>
#include <kw/kw.h>
#include <kw/kw_atomic.h>
#include <kw/systimer.h>

#define DEV KW_DT_SYSTEM_TIMER

/* Counts per second, or the end: without time no image can go on.
 * 초당 카운트 수를 얻지 못하면 종료한다. 시간 기준 없이는 어떤 이미지도 계속 실행할 수 없다. */
static uint32_t rate_or_stop(void)
{
    uint32_t f = kw_dev_is_ready(DEV) ? kw_hwtimer_get_freq(DEV) : 0u;

    if (f < KW_CFG_TICK_HZ || f % KW_CFG_TICK_HZ != 0u)
        kw_fatal_hook(5, NULL);
    return f;
}

#if KW_CFG_TICK_FROM_SYSTIMER
static void tick_cb(void *arg)
{
    (void)arg;
    kw_tick_isr();
}

void kw_systimer_start(void)
{
    if (kw_hwtimer_set_periodic(DEV, rate_or_stop() / KW_CFG_TICK_HZ, tick_cb, NULL) != KW_OK)
        kw_fatal_hook(5, NULL);
}
#else

#define NEVER       UINT64_MAX
#define NO_SHIFT    0xFFu

static struct {
    kw_drv_spin_t lock;         /* writers: start, alarm_set and the callback / start, alarm_set과 콜백이 쓴다. */
    kw_atomic_t   seq;          /* odd while base and mark change / base와 mark를 바꾸는 동안 홀수다. */
    uint64_t base;
    uint32_t mark;
    uint64_t deadline;          /* the alarm of the kernel, in ticks / 틱 단위의 커널 알람 */
    uint32_t cpt;               /* counts per tick / 틱당 카운트 수 */
    uint32_t max_ticks;         /* the farthest alarm in ticks / 가장 먼 알람까지의 틱 수 */
    uint8_t  shift;             /* log2(cpt), or NO_SHIFT: divide / log2(cpt) 값. NO_SHIFT이면 나눗셈을 쓴다. */
    uint8_t  up;                /* set once by the start, before any core schedules
                                 * 어느 코어도 스케줄링하기 전에 시작할 때 한 번 설정한다. */
} st = { .deadline = NEVER };

static uint32_t to_ticks(uint32_t counts)
{
    return st.shift != NO_SHIFT ? counts >> st.shift : counts / st.cpt;
}

/* Moves (base, mark) forward to the tick that is running. st.lock held.
 * st.lock을 잡고 (base, mark)를 현재 틱까지 전진시킨다. */
static void epoch(void)
{
    uint32_t n = to_ticks(kw_hwtimer_read(DEV) - st.mark);

    (void)kw_atomic_inc(&st.seq);
    kw_smp_mb();
    st.base += n;
    st.mark += n * st.cpt;
    kw_smp_mb();
    (void)kw_atomic_inc(&st.seq);
}

static void systimer_cb(void *arg);

/* Sets the alarm of the device for the deadline, or for the farthest count that it can: that callback only moves the pair.
 * st.lock held, right after epoch().
 * epoch() 직후 st.lock을 잡고 마감 시점에 장치 알람을 설정한다. 너무 멀면 가능한 가장 먼 값에 설정하며 이때 콜백은 쌍만
 * 전진시킨다. */
static void arm(void)
{
    uint64_t d = st.deadline <= st.base ? 0u : st.deadline - st.base;

    if (d > st.max_ticks)
        d = st.max_ticks;
    /* It cannot fail: the device is always on, and nobody else sets or cancels its alarm.
     * 장치가 항상 켜져 있고 다른 곳에서 알람을 설정하거나 취소하지 않으므로 실패할 수 없다. */
    (void)kw_hwtimer_set_alarm(DEV, st.mark + (uint32_t)d * st.cpt, systimer_cb, NULL);
}

static void systimer_cb(void *arg)
{
    uint32_t key = kw_drv_spin_lock(&st.lock);
    int due;

    (void)arg;
    epoch();
    due = st.deadline <= st.base;
    if (due)
        st.deadline = NEVER;    /* the kernel sets its next alarm itself / 커널이 다음 알람을 직접 설정한다. */
    arm();
    kw_drv_spin_unlock(&st.lock, key);
    if (due)
        kw_alarm_isr();
}

void kw_systimer_start(void)
{
    uint32_t cpt = rate_or_stop() / KW_CFG_TICK_HZ, key = kw_drv_spin_lock(&st.lock);

    st.cpt = cpt;
    st.max_ticks = 0x7FFFFFFFu / cpt;
    st.shift = NO_SHIFT;
    if ((cpt & (cpt - 1u)) == 0u)
        for (st.shift = 0; (cpt >> st.shift) != 1u; )
            st.shift++;
    st.base = 0;
    st.mark = kw_hwtimer_read(DEV);
    st.up = 1;
    arm();                      /* a deadline from before the start is kept / 시작 전에 정한 마감 시점은 유지한다. */
    kw_drv_spin_unlock(&st.lock, key);
}

uint64_t kw_systimer_ticks(void)
{
    uint32_t s, mark, c;
    uint64_t base;

    if (!st.up)
        return 0;
    do {
        s = kw_atomic_get(&st.seq);         /* with a barrier behind it / 뒤에 장벽을 둔다. */
        base = st.base;
        mark = st.mark;
        c = kw_hwtimer_read(DEV);
        kw_smp_mb();
    } while ((s & 1u) != 0u || s != kw_atomic_get(&st.seq));
    return base + to_ticks(c - mark);
}

void kw_systimer_alarm_set(uint64_t tick)
{
    uint32_t key = kw_drv_spin_lock(&st.lock);

    st.deadline = tick;
    if (st.up) {
        epoch();
        arm();
    }
    kw_drv_spin_unlock(&st.lock, key);
}
#endif /* !KW_CFG_TICK_FROM_SYSTIMER / !KW_CFG_TICK_FROM_SYSTIMER 조건 */
#endif /* KW_DT_SYSTEM_TIMER / KW_DT_SYSTEM_TIMER 설정 */

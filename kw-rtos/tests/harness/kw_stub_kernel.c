/* A one-thread stand-in for the kernel. See kw_stub_kernel.h.
 * 스레드 하나로 동작하는 커널 대역이다. kw_stub_kernel.h를 본다. */
#include <string.h>
#include <kw/kw.h>
#include <kw/device.h>
#include <kw/kw_module.h>               /* kw_mod_base() / kw_mod_base() 사용 */
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"

#define TICK_US (1000000u / KW_CFG_TICK_HZ)

static uint32_t mask_depth;             /* nesting of kw_irq_lock() and kw_spin_lock() / kw_irq_lock()과 kw_spin_lock()의 중첩 */
static uint32_t in_isr, online, isr_count, notify_bits;
static kw_thread_t the_thread, *self = &the_thread;

static kw_timer_t *timers[8];           /* those that run / 실행 중인 것들 */

static void timers_poll(void)
{
    uint32_t i;

    for (i = 0; i < 8u; i++) {
        kw_timer_t *t = timers[i];

        if (t != NULL && kw_tick_get() >= t->to.deadline) {
            timers[i] = NULL;
            t->cb(t->arg);
        }
    }
}

static void irq_poll(void)
{
    int line;

    if (!online || in_isr || mask_depth != 0u)
        return;
    in_isr = 1;
    timers_poll();
    while ((line = kw_sim_irq_next()) >= 0) {
        isr_count++;
        kw_irq_dispatch((uint32_t)line);
    }
    in_isr = 0;
}

void kw_stub_reset(void)
{
    mask_depth = 0; in_isr = 0; online = 0; isr_count = 0; notify_bits = 0;
    memset(timers, 0, sizeof timers);
    kw_sim_bus_set_irq_poll(irq_poll);
}

void kw_stub_start(void)
{
    online = 1;
    irq_poll();
}

uint32_t kw_stub_isr_count(void) { return isr_count; }

void kw_stub_pretend(kw_thread_t *t, uint32_t isr)
{
    self = t != NULL ? t : &the_thread;
    in_isr = isr;
}

uint32_t kw_irq_lock(void) { return mask_depth++; }

void kw_irq_unlock(uint32_t key)
{
    mask_depth = key;
    irq_poll();
}

uint32_t kw_spin_lock(kw_spinlock_t *l)
{
    if (l->locked)
        kw_sim_violation("spinlock taken twice", (uintptr_t)l, 0);
    l->locked = 1;
    return mask_depth++;
}

void kw_spin_unlock(kw_spinlock_t *l, uint32_t key)
{
    if (!l->locked)
        kw_sim_violation("spinlock released but not held", (uintptr_t)l, 0);
    l->locked = 0;
    mask_depth = key;
    irq_poll();
}

__attribute__((weak)) void kw_fatal_hook(int code, kw_thread_t *thread)
{
    kw_sim_violation("kw_fatal_hook(): the default stops the system", (uintptr_t)code, thread != NULL);
}

int kw_is_in_isr(void) { return (int)in_isr; }
uint32_t kw_cores_online(void) { return online; }
uint32_t kw_core_id(void) { return 0u; }
kw_thread_t *kw_thread_self(void) { return self; }
kw_tick_t kw_tick_get(void) { return kw_sim_time_us() / TICK_US; }

void kw_timer_init(kw_timer_t *t, void (*cb)(void *), void *arg)
{
    memset(t, 0, sizeof *t);
    t->cb = cb;
    t->arg = arg;
}

int kw_timer_stop(kw_timer_t *t)
{
    uint32_t i;

    for (i = 0; i < 8u; i++)
        if (timers[i] == t)
            timers[i] = NULL;
    return KW_OK;
}

int kw_timer_start(kw_timer_t *t, uint32_t delay, uint32_t period)
{
    uint32_t i;

    (void)kw_timer_stop(t);
    t->to.deadline = kw_tick_get() + (delay != 0u ? delay : 1u);
    for (i = 0; i < 8u && timers[i] != NULL; i++)
        ;
    if (i == 8u || period != 0u)
        kw_sim_violation("stub kernel: too many timers, or a periodic one", (uintptr_t)t, period);
    else
        timers[i] = t;
    return KW_OK;
}

static struct { const char *lo, *hi; } modules[2];
void kw_stub_module(uint32_t n, const void *lo, const void *hi)
{
    if ((uintptr_t)lo & 3u)
        kw_sim_violation("the block of a module is not aligned", (uintptr_t)lo, 0);
    modules[n].lo = lo;
    modules[n].hi = hi;
}

const void *kw_mod_base(const void *addr)
{
    uint32_t n;

    for (n = 0; n < 2u; n++)
        if (modules[n].hi != NULL && (const char *)addr >= modules[n].lo && (const char *)addr < modules[n].hi)
            return modules[n].lo;
    return NULL;
}

static int may_block(const char *what)
{
    if (in_isr) {
        kw_sim_violation(what, 1, 0);
        return KW_EISR;
    }
    if (mask_depth != 0u) {
        kw_sim_violation("blocking call with interrupts masked or a spinlock held", mask_depth, 0);
        return KW_EISR;
    }
    return KW_OK;
}

void kw_mutex_init(kw_mutex_t *m)
{
    m->owner = NULL;
    m->nest = 0;
}

int kw_mutex_lock(kw_mutex_t *m, uint32_t timeout)
{
    int r = timeout == KW_NO_WAIT && !in_isr ? KW_OK : may_block("mutex taken in an interrupt handler");

    if (r < 0 && in_isr)
        return r;                   /* masked but free, as here: the real kernel grants it
                                     * 여기처럼 인터럽트가 마스킹돼도 비어 있으면 실제 커널은 획득을 허용한다. */
    m->owner = self;                /* one thread: never contended / 스레드가 하나여서 경합이 없다. */
    m->nest++;
    return KW_OK;
}

int kw_mutex_unlock(kw_mutex_t *m)
{
    if (m->nest == 0u || in_isr) {
        kw_sim_violation("mutex released but not held", (uintptr_t)m, 0);
        return KW_EPERM;
    }
    if (--m->nest == 0u)
        m->owner = NULL;
    return KW_OK;
}

int kw_mutex_idle(kw_mutex_t *m) { return m->owner == NULL; }

int kw_thread_notify(kw_thread_t *t, uint32_t bits)
{
    if (t != &the_thread)
        return KW_EINVAL;
    notify_bits |= bits;
    return KW_OK;
}

int kw_thread_notify_wait(uint32_t mask, uint32_t timeout, uint32_t *out)
{
    uint32_t got, forever = 0;
    int r = may_block("kw_thread_notify_wait in an interrupt handler");

    if (r < 0)
        return r;
    /* "Blocked": virtual time passes tick by tick; interrupt handlers run.
     * "차단" 중에는 가상 시간이 한 틱씩 흐르고 인터럽트 핸들러가 실행된다. */
    while (!(notify_bits & mask) && timeout != 0u) {
        kw_sim_time_advance(TICK_US);
        if (timeout != KW_FOREVER) {
            timeout--;
        } else if (++forever > 1000000u) {
            kw_sim_violation("thread blocked for ever: nothing wakes it", mask, 0);
            break;
        }
    }
    got = notify_bits & mask;
    notify_bits &= ~got;
    if (out != NULL)
        *out = got;
    return got ? KW_OK : KW_ETIMEOUT;
}

int kw_thread_sleep(uint32_t ticks)
{
    int r = may_block("kw_thread_sleep in an interrupt handler");

    if (r == KW_OK && ticks == KW_FOREVER) {
        kw_sim_violation("thread sleeps for ever: nothing wakes it", 0, 0);
        return r;
    }
    while (r == KW_OK && ticks-- != 0u)
        kw_sim_time_advance(TICK_US);
    return r;
}

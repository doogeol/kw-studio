/* kw-rtos: register polling, FIFO helpers, sleeps and waits of drivers.
 * kw-rtos 드라이버용 레지스터 폴링, FIFO 보조 함수, 수면, 대기 처리다. */
#include <kw/drv_os.h>
#include <kw/kw_arch.h>
#include <kw/kw_atomic.h>
#include <kw/reg.h>
#include <kw/kw_export.h>

KW_EXPORT_HEADER(device_drv, "kw/device.h");
KW_EXPORT_HEADER(device_drv, "kw/drv_os.h");
KW_EXPORT_HEADER(device_drv, "kw/reg.h");
KW_EXPORT_HEADER(device_drv, "kw/dma_map.h");
KW_EXPORT_RULE(device_drv, "const " KW_EXPORT_CODES " KW_CFG_DMA_CACHE_LINE "      /* through KW_DMA_ALIGN and kw_dma_map()
     * KW_DMA_ALIGN과 kw_dma_map()을 통해 사용한다. */
               "KW_DMA_TO_DEVICE KW_DMA_FROM_DEVICE KW_DMA_BIDIRECTIONAL KW_NOTIFY_DRV");
KW_EXPORT_RULE(device_drv, "nofollow kw_thread");               /* struct kw_drv_wait points to it
                                                                 * struct kw_drv_wait가 가리키는 대상이다. */

/* ---- register polling --------------------------------------------------------------------------------
 * 레지스터 폴링 */
int kw_reg_poll8(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us)
{
    while ((kw_reg_read8(addr) & mask) != value) {
        if (timeout_us-- == 0u)
            return KW_ETIMEOUT;         /* the read above came after the last delay / 위의 읽기는 마지막 지연 뒤에 수행했다. */
        kw_drv_udelay(1u);
    }
    return KW_OK;
}
KW_EXPORT(device_drv, kw_reg_poll8);

int kw_reg_poll16(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us)
{
    while ((kw_reg_read16(addr) & mask) != value) {
        if (timeout_us-- == 0u)
            return KW_ETIMEOUT;
        kw_drv_udelay(1u);
    }
    return KW_OK;
}
KW_EXPORT(device_drv, kw_reg_poll16);

int kw_reg_poll32(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us)
{
    while ((kw_reg_read32(addr) & mask) != value) {
        if (timeout_us-- == 0u)
            return KW_ETIMEOUT;
        kw_drv_udelay(1u);
    }
    return KW_OK;
}
KW_EXPORT(device_drv, kw_reg_poll32);

/* ---- FIFO registers ----------------------------------------------------------------------------------
 * FIFO 레지스터 */
void kw_reg_read_rep8(uintptr_t addr, uint8_t *buf, uint32_t count)
{
    while (count-- != 0u)
        *buf++ = kw_reg_read8(addr);
}
KW_EXPORT(device_drv, kw_reg_read_rep8);

void kw_reg_write_rep8(uintptr_t addr, const uint8_t *buf, uint32_t count)
{
    while (count-- != 0u)
        kw_reg_write8(addr, *buf++);
}
KW_EXPORT(device_drv, kw_reg_write_rep8);

void kw_reg_read_rep32(uintptr_t addr, uint8_t *buf, uint32_t words)
{
    uint32_t w;

    for (; words != 0u; words--, buf += 4) {
        w = kw_reg_read32(addr);
        buf[0] = (uint8_t)w;
        buf[1] = (uint8_t)(w >> 8);
        buf[2] = (uint8_t)(w >> 16);
        buf[3] = (uint8_t)(w >> 24);
    }
}
KW_EXPORT(device_drv, kw_reg_read_rep32);

void kw_reg_write_rep32(uintptr_t addr, const uint8_t *buf, uint32_t words)
{
    for (; words != 0u; words--, buf += 4)
        kw_reg_write32(addr, (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) | ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24));
}
KW_EXPORT(device_drv, kw_reg_write_rep32);

/* ---- sleeps ------------------------------------------------------------------------------------------
 * 수면 */
#define TICK_US (1000000u / KW_CFG_TICK_HZ)

int kw_drv_can_block(void)
{
    uint32_t key = kw_irq_lock();       /* the caller stays on this core until the unlock
                                         * 잠금을 풀 때까지 호출자는 이 코어에 머문다. */
    int yes = KW_ARCH_KEY_UNMASKED(key) && !kw_is_in_isr() && ((kw_cores_online() >> kw_core_id()) & 1u) != 0u;

    kw_irq_unlock(key);
    return yes;
}
KW_EXPORT(device_drv, kw_drv_can_block);

void kw_drv_sleep(uint32_t us)
{
    kw_tick_t now, end;

    if (us != 0u && kw_drv_can_block()) {
        /* Whole ticks, rounded up, plus one for the tick that is already running.
         * 틱 단위로 올림하고 이미 진행 중인 틱을 위해 하나를 더한다. */
        end = kw_tick_get() + us / TICK_US + (us % TICK_US != 0u) + 1u;
        while ((now = kw_tick_get()) < end)                 /* kw_thread_wakeup() may end a sleep early
                                                             * kw_thread_wakeup()이 수면을 일찍 끝낼 수 있다. */
            if (kw_thread_sleep((uint32_t)(end - now)) != KW_OK)
                break;
        if (now >= end)
            return;
    }
    kw_drv_udelay(us);
}
KW_EXPORT(device_drv, kw_drv_sleep);

/* ---- waits -------------------------------------------------------------------------------------------
 * 대기 */
#if KW_CFG_DRIVER_MODEL
/* Calls the driver's own interrupt handler once per microsecond until the wait is over; the real one must not interrupt
 * it. KW_ETIMEOUT, or the result of the last call: 0 if a real handler has ended the wait meanwhile, on another core.
 * 대기가 끝날 때까지 1마이크로초마다 드라이버 자체의 인터럽트 핸들러를 호출한다. 실제 핸들러가 이를 중단하면 안 된다.
 * KW_ETIMEOUT 또는 마지막 호출 결과를 반환한다. 그사이 다른 코어의 실제 핸들러가 대기를 끝냈으면 0이다. */
static int wait_poll(struct kw_drv_wait *w, const struct kw_device *dev,
                     int (*service)(const struct kw_device *dev), uint32_t timeout_us)
{
    for (;;) {
        uint32_t key = kw_irq_lock();
        int work = service(dev);

        kw_irq_unlock(key);
        if (w->done)
            return work;
        if (timeout_us-- == 0u)
            return KW_ETIMEOUT;
        kw_drv_udelay(1u);
    }
}

uint32_t kw_drv_irq_missed;

/* A blocked wait looks every 20 ms whether the lines of its device are still on. Without loadable drivers they are:
 * suspend() waits for the operation before they go off.
 * 블록된 대기는 20 ms마다 장치 라인이 여전히 켜져 있는지 확인한다. 동적 로드 드라이버가 없으면 suspend()가 작업이 끝나야
 * 라인을 끄므로 라인이 계속 켜져 있다. */
#if KW_CFG_DRIVER_MODULES
#define LOOK_TICKS       (KW_CFG_TICK_HZ / 50u + 1u)
#define MAX_BLOCK(ticks) ((ticks) < LOOK_TICKS ? (ticks) : LOOK_TICKS)
#else
#define MAX_BLOCK(ticks) (ticks)
#endif

void kw_drv_wait_prepare(struct kw_drv_wait *w, const struct kw_device *dev)
{
    w->done = 0;
    /* Block only where an interrupt can wake a thread: THIS core schedules (a thread never runs on another kind of
     * core), the caller is no handler, the lines of the device are on. Masked interrupts are not asked for here:
     * kw_drv_wait() reports that mistake instead of polling with them masked.
     * 인터럽트가 스레드를 깨울 수 있을 때만 블록한다. 이 코어에서 스케줄링 중이고(그렇지 않은 코어에서는 스레드가 실행되지
     * 않는다) 호출자가 핸들러가 아니며 장치 라인이 켜져 있어야 한다. 인터럽트 마스킹 여부는 여기서 확인하지 않는다. 마스킹
     * 상태로 폴링하지 않고 kw_drv_wait()가 오류를 보고한다. */
    w->waiter = (((kw_cores_online() >> kw_core_id()) & 1u) != 0u && !kw_is_in_isr() &&
                 (dev->state->flags & KW_DEV_F_IRQ)) ? kw_thread_self() : NULL;
    kw_smp_mb();                    /* both stores are visible before the hardware is started
                                     * 하드웨어를 시작하기 전에 두 쓰기가 모두 보인다. */
}
KW_EXPORT(device_drv, kw_drv_wait_prepare);

int kw_drv_wait(struct kw_drv_wait *w, const struct kw_device *dev,
                int (*service)(const struct kw_device *dev), uint32_t timeout_us)
{
    uint32_t part, left = 1;        /* ticks until the time-out of a blocked wait; 0: time is up
                                     * 블록 대기의 시간 초과까지 남은 틱 수다. 0이면 시간이 다 됐다. */
    int r = KW_OK;

    if (w->waiter != NULL) {
        /* Whole ticks, plus one for the rest and one for the tick that is already running.
         * 온전한 틱 수에 나머지용 한 틱과 이미 진행 중인 틱 하나를 더한다. */
        left = timeout_us / TICK_US + 2u;
        /* The lines go off when the driver is unregistered: its remove() waits for this operation, whose thread holds no
         * reference (class with a lock). No interrupt comes any more, so the rest is polled.
         * 드라이버 등록을 해제하면 라인이 꺼진다. remove()는 장치 참조를 잡지 않은 스레드의 이 작업을 기다린다(잠금이 있는
         * 클래스). 더는 인터럽트가 오지 않으므로 나머지는 폴링한다. */
        while (!w->done && r != KW_EISR && (dev->state->flags & KW_DEV_F_IRQ)) {
            part = MAX_BLOCK(left);
            r = kw_thread_notify_wait(KW_NOTIFY_DRV, part, NULL);
            if (r == KW_ETIMEOUT && (left -= part) == 0u) {
                timeout_us = 0;     /* one more look at the hardware / 하드웨어를 한 번 더 확인한다. */
                break;
            }
        }
        w->waiter = NULL;           /* a late interrupt wakes nobody / 늦게 온 인터럽트가 아무도 깨우지 않게 한다. */
        if (r == KW_EISR)
            return r;               /* the caller may not block, and time may stand still for it
                                     * 호출자가 블록할 수 없고 시간도 흐르지 않을 수 있다. */
    }
    if (!w->done) {
        r = wait_poll(w, dev, service, timeout_us);
        if (r < 0)
            return r;
        if (left == 0u)             /* it had finished, but the interrupt did not arrive (wrong line number, line masked)
                                     * 작업은 끝났지만 라인 번호가 잘못됐거나 마스킹돼 인터럽트가 오지 않았다. */
            kw_drv_irq_missed += (uint32_t)r;
    }
#if KW_CFG_NUM_CORES > 1
    while (w->done == 1u) {         /* a handler on the interrupt core is still inside kw_drv_wake() and uses the
                                     * 인터럽트 코어의 핸들러가 아직 kw_drv_wake() 안에서 곧 종료될 수 있는 */
    }                               /* control block of this thread, which may end soon: do not return before it
                                     * 이 스레드의 제어 블록을 쓰고 있으므로 핸들러보다 먼저 반환하지 않는다. */
#endif
    /* What the handler has written, on any core, is seen by the caller, who takes no lock after KW_OK. A wait that
     * finds the operation finished already has made no kernel call since the load of w->done.
     * 어느 코어의 핸들러가 썼든 호출자가 그 내용을 본다. 호출자는 KW_OK 뒤에 잠금을 잡지 않는다. 이미 끝난 작업을 확인한
     * 대기는 w->done을 읽은 뒤 커널을 호출한 적이 없다. */
    kw_smp_mb();
    return KW_OK;
}
KW_EXPORT(device_drv, kw_drv_wait);

void kw_drv_wake(struct kw_drv_wait *w)
{
    kw_thread_t *t;

    w->done = 1;                    /* before the notification: a thread that wakes up and finds 0 would block again
                                     * 알림 전에 설정한다. 깨어난 스레드가 0을 보면 다시 블록한다. */
    t = w->waiter;
    if (t != NULL)
        (void)kw_thread_notify(t, KW_NOTIFY_DRV);
#if KW_CFG_NUM_CORES > 1
    kw_smp_mb();
    w->done = 2;                    /* the waiting thread is not touched any more: it may go on
                                     * 더는 대기 스레드에 접근하지 않으므로 실행을 계속해도 된다. */
#endif
}
KW_EXPORT(device_drv, kw_drv_wake);
#endif /* KW_CFG_DRIVER_MODEL / KW_CFG_DRIVER_MODEL 설정 */

/* A function of the architecture: kw_drv_udelay() is inline in modules, too.
 * 아키텍처 함수다. 모듈에서도 kw_drv_udelay()는 인라인이다. */
KW_EXPORT(device_drv, kw_arch_busy_wait);

/* Supervision (kw/supervise.h): a kernel timer looks at every client in every period, and feeds the hardware watchdog while
 * none is late.
 * 감시 기능이다(kw/supervise.h). 커널 타이머가 매 주기에 모든 클라이언트를 확인하고 늦은 클라이언트가 없는 동안 하드웨어
 * watchdog을 갱신한다. */
#include <stddef.h>
#include "diag.h"
#include <kw/crash.h>
#include <kw/kw.h>
#include <kw/kw_export.h>
#include <kw/recovery.h>
#include <kw/supervise.h>
#include "devicetree_generated.h"
#if KW_CFG_DRIVER_MODEL && KW_DT_CLASS_WATCHDOG > 0
#define HAS_WDT 1
#include <kw/drivers/watchdog.h>
#else                               /* no device that anybody could pass to kw_sup_start()
                                     * kw_sup_start()에 넘길 수 있는 장치가 없다 */
#define HAS_WDT 0
#endif

/* `left` is written under the lock only, `seen` is a byte of its own: a check-in is one store, and none gets lost.
 * `left`는 잠금을 잡은 상태에서만 쓰며 `seen`은 독립된 한 바이트다. 한 번의 쓰기로 생존을 알리고 어떤 알림도 놓치지 않는다. */
struct client {
    const char *name;               /* NULL: free / NULL이면 빈 항목 */
    uint8_t period, left;           /* runs of the timer: the time-out, and what is left of it
                                     * 타이머 실행 횟수로 표시한 타임아웃과 남은 시간 */
    volatile uint8_t seen;
};

static struct client clients[KW_CFG_SUP_CLIENTS];
static struct {
    kw_timer_t timer;
    kw_spinlock_t lock;             /* the clients and period_ms / 클라이언트와 period_ms */
#if HAS_WDT
    const struct kw_device *wdt;    /* NULL: there is none to feed / NULL이면 갱신할 watchdog이 없다 */
#endif
    uint32_t period_ms;             /* 0: not started / 0이면 시작 전 */
    uint8_t tripped;                /* a client was late: nobody feeds from there on
                                     * 한 클라이언트가 늦었으므로 이제부터 아무도 갱신하지 않는다 */
} sup;

__attribute__((weak)) void kw_sup_miss_hook(int id, const char *name)
{
    (void)id;
    (void)name;
#if KW_CFG_RECOVERY
    kw_recovery_act(KW_CRASH_SUPERVISION);
#endif
}

/* The kernel timer. A client is late between `period` and `period` + 1 runs after its last check-in, never earlier: the first
 * run after a check-in only starts the count.
 * 커널 타이머다. 마지막 생존 알림 뒤 타이머가 `period`번에서 `period` + 1번 실행되는 사이에 클라이언트가 늦었다고 판단하며 그
 * 전에는 늦었다고 보지 않는다. 알림 직후 첫 실행에서는 횟수만 세기 시작한다. */
static void tick(void *arg)
{
    uint32_t i, key, late = KW_CFG_SUP_CLIENTS;
    const char *name = NULL;

    (void)arg;
    if (sup.tripped)
        return;
    key = kw_spin_lock(&sup.lock);
    for (i = 0; i < KW_CFG_SUP_CLIENTS && late == KW_CFG_SUP_CLIENTS; i++) {
        struct client *c = &clients[i];

        if (c->name == NULL)
            continue;
        if (c->seen) {
            c->seen = 0;
            c->left = c->period;
        } else if (c->left == 0u || --c->left == 0u) {
            late = i;
            name = c->name;
            sup.tripped = 1;
        }
    }
    kw_spin_unlock(&sup.lock, key);
    if (late != KW_CFG_SUP_CLIENTS) {
#if KW_CFG_CRASH_RECORD
        kw_crash_capture(KW_CRASH_SUPERVISION, late, NULL, name, (uint32_t)(uintptr_t)name, 0u);
#endif
        kw_sup_miss_hook((int)late, name);
        return;
    }
#if HAS_WDT
    if (sup.wdt != NULL)
        (void)kw_wdt_feed(sup.wdt);
#endif
}

int kw_sup_start(const struct kw_device *wdt, uint32_t period_ms)
{
    uint32_t key, ticks;
    int r = KW_OK;

    if (period_ms == 0u || period_ms > 60000u)
        return KW_EINVAL;
#if HAS_WDT
    if (wdt != NULL) {
        uint32_t limit;

        KW_DEVICE_REQUIRE(WATCHDOG, wdt);

        if (kw_wdt_trial_hold())        /* the watchdog belongs to the loader until the trial is confirmed: no access
                                         * 시험 부팅이 확정될 때까지 watchdog은 로더 소유이므로 접근하지 않는다 */
            return KW_EPERM;
        limit = kw_wdt_get_timeout(wdt);
        if (limit != 0u && limit < 3u * period_ms)
            return KW_EINVAL;
    }
#else
    if (wdt != NULL)
        return KW_EINVAL;
#endif
    key = kw_spin_lock(&sup.lock);
    if (sup.period_ms != 0u)
        r = KW_EBUSY;
    else
        sup.period_ms = period_ms;
    kw_spin_unlock(&sup.lock, key);
    if (r != KW_OK)
        return r;
#if HAS_WDT
    /* At the last level a failure is to halt with its record in RAM: a watchdog would end that. One that an earlier stage has
     * started would end every run after its time-out, with nobody to feed it: it is stopped, or fed if that cannot be done.
     * 마지막 단계에서는 실패 시 RAM에 기록을 남기고 정지해야 하는데 watchdog이 이를 끝낼 수 있다. 이전 단계가 시작한
     * watchdog은 갱신할 주체가 없어 타임아웃마다 실행을 끝내므로 정지시키고, 정지할 수 없으면 갱신한다. */
    if (wdt != NULL && (kw_recovery_level() != KW_RECOVERY_LAST || kw_wdt_stop(wdt) != KW_OK)) {
        r = kw_recovery_level() != KW_RECOVERY_LAST ? kw_wdt_start(wdt) : KW_OK;
        if (r != KW_OK) {
            sup.period_ms = 0;
            return r;
        }
        sup.wdt = wdt;
    }
#endif
    /* KW_MS(period_ms) without its division of 64 bits, which is a function of 600 bytes on a Cortex-M0.
     * KW_MS(period_ms)를 64비트 나눗셈 없이 계산한다. Cortex-M0에서 그 나눗셈은 600바이트짜리 함수다. */
    ticks = period_ms * (KW_CFG_TICK_HZ / 1000u) + (period_ms * (KW_CFG_TICK_HZ % 1000u) + 999u) / 1000u;
    kw_timer_init(&sup.timer, tick, NULL);
    return kw_timer_start(&sup.timer, ticks, ticks);
}

int kw_sup_register(const char *name, uint32_t timeout_ms)
{
    uint32_t i, key, runs;
    int r = KW_ENOSPC;

    if (name == NULL || timeout_ms == 0u)
        return KW_EINVAL;
    key = kw_spin_lock(&sup.lock);
    runs = sup.period_ms != 0u ? (timeout_ms - 1u) / sup.period_ms + 1u : 0u;
    if (runs == 0u || runs > 255u)
        r = KW_EINVAL;
    for (i = 0; i < KW_CFG_SUP_CLIENTS && r == KW_ENOSPC; i++) {
        if (clients[i].name != NULL)
            continue;
        clients[i] = (struct client){ .name = name, .period = (uint8_t)runs, .left = (uint8_t)runs, .seen = 1 };
        r = (int)i;
    }
    kw_spin_unlock(&sup.lock, key);
    return r;
}

void kw_sup_checkin(int id)
{
    if ((uint32_t)id < KW_CFG_SUP_CLIENTS)
        clients[id].seen = 1;
}

int kw_sup_unregister(int id)
{
    uint32_t key;
    int r = KW_EINVAL;

    if ((uint32_t)id >= KW_CFG_SUP_CLIENTS)
        return r;
    key = kw_spin_lock(&sup.lock);
    if (clients[id].name != NULL) {
        clients[id].name = NULL;
        r = KW_OK;
    }
    kw_spin_unlock(&sup.lock, key);
    return r;
}

uint32_t kw_sup_purge_range(uintptr_t lo, uintptr_t hi)
{
    uint32_t i, n = 0, key = kw_spin_lock(&sup.lock);

    for (i = 0; i < KW_CFG_SUP_CLIENTS; i++) {
        if (clients[i].name != NULL && (uintptr_t)clients[i].name - lo < hi - lo) {
            clients[i].name = NULL;
            n++;
        }
    }
    kw_spin_unlock(&sup.lock, key);
    return n;
}

const char *kw_diag_sup_client(uint32_t i, uint32_t *period, uint32_t *left)
{
    uint32_t key = kw_spin_lock(&sup.lock);
    const char *name = clients[i].name;

    *period = clients[i].period;
    *left = clients[i].left;
    kw_spin_unlock(&sup.lock, key);
    return name;
}

KW_EXPORT_HEADER(diag, "kw/supervise.h");
KW_EXPORT(diag, kw_sup_register);
KW_EXPORT(diag, kw_sup_checkin);
KW_EXPORT(diag, kw_sup_unregister);

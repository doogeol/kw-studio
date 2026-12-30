/* Host test of driver xtimer on the REAL kernel: a thread cancels an alarm whose callback runs on the core of the device
 * interrupts and is about to set the next one, sometimes behind a cancel of its own. Core 0 lets the time pass and so takes the interrupts; the canceller runs on
 * another core.
 * 실제 커널에서 xtimer 드라이버를 호스트로 테스트한다. 장치 인터럽트 코어에서 콜백이 실행되며 다음 알람을 설정하려 할 때 다른
 * 스레드가 알람을 취소한다. 콜백 자체가 먼저 취소하는 경우도 있다. 코어 0이 시간을 진행해 인터럽트를 받고 취소 스레드는 다른
 * 코어에서 실행된다. */
#include <sched.h>
#include "devicetree_generated.h"
#include "kw_sim_bus.h"
#include "kw_test_pool.h"
#include "timer/xtimer.h"
#include "xtimer_model.h"
#include <kw/dtcfg/xtimer.h>

#define TM      (&kw_dev_st0)
#define ROUNDS  10000u
#define BATCH   1000u

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

static struct xtimer_model hw;
static uint32_t calls, inside, refused, errors, stop;

#define GET(v)      __atomic_load_n(&(v), __ATOMIC_SEQ_CST)
#define PUT(v, x)   __atomic_store_n(&(v), (x), __ATOMIC_SEQ_CST)
#define INC(v)      (void)__atomic_add_fetch(&(v), 1u, __ATOMIC_SEQ_CST)

static void again(void *arg)
{
    int r;

    PUT(inside, 1u);
    if (GET(calls) % 3u == 0u)                  /* sometimes it takes longer than the canceller to get here
                                                 * 여기까지 오는 데 취소 스레드보다 오래 걸릴 때도 있다. */
        sched_yield();
    if (GET(calls) % 2u == 0u && kw_hwtimer_cancel_alarm(TM) != KW_OK)      /* must not let go what the thread holds back
         * 스레드가 막아 둔 것을 풀면 안 된다. */
        INC(errors);
    r = kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM) + 1u, again, arg);
    if (r == KW_EBUSY)
        INC(refused);
    else if (r != KW_OK)
        INC(errors);
    INC(calls);
    PUT(inside, 0u);
}

static void time_passes(void *arg)              /* core 0 / 코어 0 */
{
    (void)arg;
    while (!GET(stop))
        kw_sim_time_advance(1);
    (void)kw_sem_give(&done);
}

static void canceller(void *arg)
{
    uint32_t i, before, n;

    (void)arg;
    for (i = 0; i < ROUNDS; i++) {
        /* Report progress only between attempts. A slow host must not stop the
         * timer while the other core is still waiting for its callback.
         * 취소 시도 사이에서만 진행을 알린다. 호스트가 느리더라도 다른 코어가
         * 콜백을 기다리는 동안 타이머를 정지하지 않는다. */
        if (i != 0u && i % BATCH == 0u)
            (void)kw_sem_give(&done);
        before = GET(calls);
        if (kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM) + 2u, again, NULL) != KW_OK) {
            INC(errors);
            continue;                           /* no callback would come / 콜백이 호출되지 않을 것이다. */
        }
        while (GET(calls) == before)
            sched_yield();
        if (kw_hwtimer_cancel_alarm(TM) != KW_OK || GET(inside))
            INC(errors);
        before = GET(calls);
        for (n = 0; n < 20u; n++)
            sched_yield();
        if (GET(calls) != before)               /* a callback after the cancel / 취소한 뒤의 콜백 */
            INC(errors);
    }
    (void)kw_sem_give(&done);
}

static void test_cancel_against_callback(void)
{
    static const struct kw_sim_region r = { KW_DT_ST0_REG_BASE, KW_DT_ST0_REG_SIZE, &xtimer_model_ops, &hw, "st0" };
    const struct xtimer_cfg *cfg = TM->cfg;
    struct kw_sim_model_cfg wires = { .irq = { KW_DT_ST0_IRQ }, .param = { 0, cfg->res.clk.id } };

    xtimer_model_init(&hw, &kw_sim_host_env, &wires);
    CHECK(kw_sim_bus_map(&r) == KW_OK && kw_dev_init(0) == 0 && kw_dev_init(1) == 0);
    spawn("time", time_passes, NULL, 12, KW_CORE(0));
    spawn("cancel", canceller, NULL, 12, KW_CORE(1));
    wait_done((ROUNDS + BATCH - 1u) / BATCH);
    PUT(stop, 1u);
    wait_done(1);
    printf("%u calls, %u refused  ", calls, refused);
    CHECK(errors == 0u && calls >= ROUNDS && refused != 0u);
    CHECK(((const struct xtimer_data *)TM->data)->cancelling == 0u && kw_sim_violations == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_cancel_against_callback)
KW_TESTS_END

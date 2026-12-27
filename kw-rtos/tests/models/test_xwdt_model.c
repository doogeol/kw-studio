/* Self test of the model of the invented watchdog, on the simulated bus.
 * 모의 버스에서 가상 watchdog 모델을 자체 테스트한다. */
#include <stdio.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "watchdog/xwdt.h"
#include "xwdt_model.h"
#include <kw/reg.h>

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define BASE    0x4000u
static uint32_t rd(uint32_t off) { return kw_reg_read32(BASE + off); }
static void wr(uint32_t off, uint32_t val) { kw_reg_write32(BASE + off, val); }

static struct xwdt_model m;

static void reset(uint32_t stoppable, uint32_t boot_ms)
{
    static const struct kw_sim_region r = { BASE, 0x20, &xwdt_model_ops, &m, "wdt" };
    struct kw_sim_model_cfg cfg = { .param = { stoppable, boot_ms } };

    kw_sim_bus_reset();
    kw_stub_reset();
    xwdt_model_init(&m, &kw_sim_host_env, &cfg);
    CHECK(kw_sim_bus_map(&r) == 0);
}

/* 1 if the last action broke `n` rules; forgets them.
 * 마지막 동작이 n개 규칙을 어겼으면 1을 반환하고 위반 기록을 지운다. */
static int broken(uint32_t n)
{
    uint32_t seen = kw_sim_violations;

    kw_sim_violations = 0;
    return seen == n;
}

int main(void)
{
    reset(1, 0);
    CHECK(rd(XWDT_CTRL) == 0u && rd(XWDT_COUNT) == 0u && rd(XWDT_CAUSE) == 0u);
    wr(XWDT_LOAD, 125);
    wr(XWDT_CTRL, XWDT_CTRL_EN);
    kw_sim_time_advance(400000);
    CHECK(rd(XWDT_COUNT) == 600u);
    wr(XWDT_LOAD, 250);                                         /* counts from the next feed on / 다음 갱신부터 센다. */
    CHECK(rd(XWDT_COUNT) == 600u);
    wr(XWDT_FEED, XWDT_FEED_VALUE);
    CHECK(rd(XWDT_COUNT) == 2000u && broken(0));
    wr(XWDT_CTRL, 0);                                           /* no key / 키가 없다. */
    CHECK(broken(1) && rd(XWDT_CTRL) == XWDT_CTRL_EN);
    wr(XWDT_KEY, XWDT_KEY_VALUE);
    wr(XWDT_FEED, XWDT_FEED_VALUE);                             /* something between the two writes
                                                                 * 두 쓰기 사이에 다른 동작이 끼어든다. */
    wr(XWDT_CTRL, 0);
    CHECK(broken(1) && rd(XWDT_CTRL) == XWDT_CTRL_EN);
    wr(XWDT_KEY, XWDT_KEY_VALUE);
    wr(XWDT_CTRL, 0);
    CHECK(rd(XWDT_CTRL) == 0u && rd(XWDT_COUNT) == 0u && broken(0));
    wr(XWDT_KEY, 1);
    wr(XWDT_FEED, 0);
    wr(XWDT_LOAD, 0);
    CHECK(broken(3));
    wr(XWDT_LOAD, 0x1000);
    CHECK(broken(2));                                           /* a reserved bit, and the value 0 that is left
                                                                 * 예약 비트와 남은 값 0 */
    reset(0, 1001);                                             /* runs already, and nobody stops it
                                                                 * 이미 실행 중이며 아무도 정지시키지 않는다. */
    CHECK(rd(XWDT_LOAD) == 126u && rd(XWDT_COUNT) == 1008u);
    wr(XWDT_KEY, XWDT_KEY_VALUE);
    wr(XWDT_CTRL, 0);
    CHECK(broken(1) && m.refused == 1u);
    kw_sim_time_advance(1007999);
    CHECK(m.expired == 0u && rd(XWDT_COUNT) == 1u);
    kw_sim_time_advance(1);
    CHECK(m.expired == 1u && rd(XWDT_CTRL) == 0u && rd(XWDT_CAUSE) == XWDT_CAUSE_WDT);
    xwdt_model_reboot(&m);
    CHECK(rd(XWDT_CAUSE) == XWDT_CAUSE_WDT && rd(XWDT_LOAD) == 4095u);
    wr(XWDT_CAUSE, XWDT_CAUSE_WDT);
    CHECK(rd(XWDT_CAUSE) == 0u && broken(0));
    CHECK(kw_sim_violations == 0u);
    if (failures != 0)
        printf("last violation: %s\n", kw_sim_last_violation());
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

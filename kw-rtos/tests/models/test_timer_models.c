/* Self test of the models of timers: the invented one of driver xtimer, SysTick and the CLINT, on the simulated bus. What a
 * driver relies on, and what the model must refuse.
 * 모의 버스에서 xtimer 드라이버용 가상 타이머, SysTick, CLINT 모델을 자체 테스트한다. 드라이버가 의존하는 동작과 모델이
 * 거부해야 하는 동작을 확인한다. */
#include <stdio.h>
#include "clint_model.h"
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "systick_model.h"
#include "timer/xtimer.h"
#include "xtimer_model.h"
#include <kw/reg.h>

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define BASE    0x2000u
#define LINE    4u
static uint32_t rd(uint32_t off) { return kw_reg_read32(BASE + off); }
static void wr(uint32_t off, uint32_t val) { kw_reg_write32(BASE + off, val); }

static void place(const struct kw_sim_model_ops *ops, void *model, uint32_t size)
{
    static struct kw_sim_region r;

    r = (struct kw_sim_region){ BASE, size, ops, model, "timer" };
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

/* ---- xtimer ----
 * xtimer 테스트 */
static struct xtimer_model x;
static struct clk_reg_model clk;

static void test_xtimer(void)
{
    struct kw_sim_model_cfg cfg = { .irq = { LINE }, .param = { 0xFFFFFFF0u, 2000000u, 0x10u, 3u }, .link = { &clk } };

    kw_sim_bus_reset();
    kw_stub_reset();
    clk_reg_model_init(&clk, &kw_sim_host_env, NULL);
    clk_reg_model_set(&clk, 0x10u, 1u << 3);
    xtimer_model_init(&x, &kw_sim_host_env, &cfg);
    place(&xtimer_model_ops, &x, 0x20u);
    kw_sim_time_advance(10);
    CHECK(rd(XTIMER_COUNT) == 0xFFFFFFF0u);                     /* off / 꺼짐 */
    wr(XTIMER_CTRL, XTIMER_CTRL_EN);
    kw_sim_time_advance(4);
    CHECK(rd(XTIMER_COUNT) == 0xFFFFFFF8u);
    wr(XTIMER_PRESCALE, 1);
    kw_sim_time_advance(10);
    CHECK(rd(XTIMER_COUNT) == 2u && rd(XTIMER_STATUS) == XTIMER_STATUS_MATCH);      /* CMP is 0 after the reset
         * 리셋 후 CMP는 0이다. */
    CHECK(kw_sim_irq_level(LINE) == 0);
    wr(XTIMER_CTRL, XTIMER_CTRL_EN | XTIMER_CTRL_IE);
    CHECK(kw_sim_irq_level(LINE) == 1);
    wr(XTIMER_STATUS, XTIMER_STATUS_MATCH);
    CHECK(kw_sim_irq_level(LINE) == 0);
    wr(XTIMER_CMP, 2);                                          /* it has this value already: no match until it comes again
                                                                 * 이미 이 값이므로 같은 값이 다시 올 때까지 일치하지 않는다. */
    kw_sim_time_advance(100);
    CHECK(rd(XTIMER_STATUS) == 0u && x.matches == 1u);
    wr(XTIMER_CMP, 103);
    kw_sim_time_advance(1);
    CHECK(kw_sim_irq_level(LINE) == 1 && rd(XTIMER_CMP) == 103u);
    kw_sim_time_advance(0xFFFFFFFFu);
    wr(XTIMER_STATUS, XTIMER_STATUS_MATCH);
    CHECK(rd(XTIMER_COUNT) == 102u && rd(XTIMER_STATUS) == 0u);
    kw_sim_time_advance(1);
    CHECK(rd(XTIMER_STATUS) == XTIMER_STATUS_MATCH);            /* 2^32 counts later / 2^32카운트 후 */
    wr(XTIMER_STATUS, XTIMER_STATUS_MATCH);
    /* Periodic: CMP moves when MATCH becomes set, and not while it is set.
     * 주기 모드에서 CMP는 MATCH가 설정되는 순간 이동하며 이미 설정된 동안에는 이동하지 않는다. */
    wr(XTIMER_CTRL, XTIMER_CTRL_EN | XTIMER_CTRL_PERIODIC);
    wr(XTIMER_PERIOD, 10);
    wr(XTIMER_CMP, 110);
    kw_sim_time_advance(35);
    CHECK(rd(XTIMER_CMP) == 120u && rd(XTIMER_STATUS) == XTIMER_STATUS_MATCH);
    wr(XTIMER_STATUS, XTIMER_STATUS_MATCH);
    kw_sim_time_advance(35);
    CHECK(rd(XTIMER_CMP) == 120u && rd(XTIMER_STATUS) == 0u);   /* passed while MATCH was set: lost
                                                                 * MATCH가 설정된 동안 지났으므로 놓쳤다. */
    wr(XTIMER_FORCE, 1);
    CHECK(rd(XTIMER_CMP) == 130u && rd(XTIMER_STATUS) == XTIMER_STATUS_MATCH && x.forced == 1u);
    CHECK(broken(0));
    wr(XTIMER_COUNT, 0);
    CHECK(broken(1));
    wr(XTIMER_CTRL, 8);
    CHECK(broken(1));
    (void)kw_reg_read16(BASE + XTIMER_CMP);
    CHECK(broken(1));
    wr(XTIMER_CTRL, XTIMER_CTRL_EN);
    (void)xtimer_model_count(&x);
    clk_reg_model_set(&clk, 0x10u, 0u);
    kw_sim_time_advance(1000);
    CHECK(rd(XTIMER_COUNT) == 0xFFFFFFFFu && broken(1));        /* without a clock / 클록 없음 */
    clk_reg_model_set(&clk, 0x10u, 1u << 3);
    CHECK(rd(XTIMER_COUNT) == 173u && broken(0));               /* it has stood still / 멈춰 있었다. */
}

/* ---- SysTick ----
 * SysTick 테스트 */
#define SYST_CSR    0x0u
#define SYST_RVR    0x4u
#define SYST_CVR    0x8u
#define SYST_CALIB  0xCu
#define COUNTFLAG   (1u << 16)

static void test_systick(void)
{
    static struct systick_model s;
    struct kw_sim_model_cfg cfg = { .irq = { LINE }, .param = { 8000000u, 0, 79999u } };
    uint32_t v;

    kw_sim_bus_reset();
    systick_model_init(&s, &kw_sim_host_env, &cfg);
    place(&systick_model_ops, &s, 0x10u);
    CHECK(rd(SYST_CSR) == 4u && rd(SYST_CALIB) == (1u << 31 | 79999u) && rd(SYST_CVR) != 0u);
    wr(SYST_RVR, 7999);                                         /* 1 ms / 시간은 1 ms */
    wr(SYST_CVR, 123);                                          /* any value: 0 / 어떤 값을 써도 0이 된다. */
    CHECK(rd(SYST_CVR) == 0u && s.pends == 0u);
    wr(SYST_CSR, 7);
    kw_sim_time_advance(1);
    CHECK(rd(SYST_CVR) == 7999u - 7u);                          /* the first of the 8 clocks has loaded it
                                                                 * 8클록 중 첫 클록에 로드했다. */
    kw_sim_time_advance(998);
    CHECK(rd(SYST_CVR) == 8u && s.pends == 0u && kw_sim_irq_level(LINE) == 0);
    kw_sim_time_advance(1);
    CHECK(rd(SYST_CVR) == 0u && s.pends == 1u && kw_sim_irq_level(LINE) == 1);
    v = rd(SYST_CSR);
    CHECK((v & COUNTFLAG) != 0u && rd(SYST_CSR) == 7u);         /* the read clears the flag / 읽으면 플래그가 지워진다. */
    systick_model_taken(&s);
    CHECK(kw_sim_irq_level(LINE) == 0);
    kw_sim_time_advance(1000);
    CHECK(s.pends == 2u && rd(SYST_CVR) == 0u);
    wr(SYST_CVR, 0);
    CHECK((rd(SYST_CSR) & COUNTFLAG) == 0u);                    /* and so does a write of the counter / 카운터에 써도 지워진다. */
    wr(SYST_CSR, 5);                                            /* without the exception / 예외 없이 동작한다. */
    kw_sim_time_advance(1000);
    CHECK(s.pends == 2u && (rd(SYST_CSR) & COUNTFLAG) != 0u);
    wr(SYST_CSR, 4);
    v = rd(SYST_CVR);
    kw_sim_time_advance(500);
    CHECK(rd(SYST_CVR) == v);                                   /* off / 꺼짐 */
    wr(SYST_RVR, 0);
    wr(SYST_CSR, 7);
    kw_sim_time_advance(100000);
    CHECK(rd(SYST_CVR) == 0u && s.pends == 2u);                 /* RVR = 0: no tick any more
                                                                 * RVR = 0이면 더는 틱이 발생하지 않는다. */
    CHECK(broken(0));
    wr(SYST_RVR, 0x01000000u);
    CHECK(broken(1));
    wr(SYST_CALIB, 0);
    CHECK(broken(1));
    cfg.param[1] = 1000000u;                                    /* a chip with a reference clock / 기준 클록이 있는 칩 */
    systick_model_init(&s, &kw_sim_host_env, &cfg);
    CHECK(rd(SYST_CSR) == 0u && rd(SYST_CALIB) >> 31 == 0u);
    wr(SYST_RVR, 99);
    wr(SYST_CVR, 0);
    wr(SYST_CSR, 3);
    kw_sim_time_advance(100);
    CHECK(s.pends == 1u && rd(SYST_CVR) == 0u && broken(0));
}

/* ---- CLINT ----
 * CLINT 테스트 */
static uint64_t mtime(void)                     /* as RV32 code reads it / RV32 코드가 읽는 방식 */
{
    uint32_t high, low;

    do {
        high = rd(CLINT_MODEL_MTIME + 4u);
        low = rd(CLINT_MODEL_MTIME);
    } while (high != rd(CLINT_MODEL_MTIME + 4u));
    return (uint64_t)high << 32 | low;
}

static void test_clint(void)
{
    static struct clint_model c;
    struct kw_sim_model_cfg cfg = { .irq = { 8, 12 }, .param = { 2 } };
    uint32_t cmp = CLINT_MODEL_MTIMECMP(1);

    kw_sim_bus_reset();
    clint_model_init(&c, &kw_sim_host_env, &cfg);
    place(&clint_model_ops, &c, CLINT_MODEL_SIZE);
    CHECK(clint_model_mtip(&c, 0) && clint_model_mtip(&c, 1) && kw_sim_irq_level(9) == 1);      /* mtimecmp is not reset
         * mtimecmp는 리셋되지 않는다. */
    wr(CLINT_MODEL_MTIME, 0xFFFFFF00u);
    CHECK(mtime() == 0xFFFFFF00u);
    /* From 0x0_FFFFFFFF to 0x1_00000100, in the order of the specification: all ones, high, low.
     * 0x0_FFFFFFFF에서 0x1_00000100으로 변경한다. 명세대로 모든 비트를 1로 쓴 뒤 상위 워드, 하위 워드 순으로 쓴다. */
    wr(cmp + 4u, 0);
    wr(cmp, 0xFFFFFFFFu);
    CHECK(!clint_model_mtip(&c, 1) && kw_sim_irq_level(9) == 0 && kw_sim_irq_level(8) == 1);
    c.rises[1] = 0;
    wr(cmp, 0xFFFFFFFFu);
    wr(cmp + 4u, 1);
    wr(cmp, 0x100u);
    CHECK(c.rises[1] == 0u);
    kw_sim_time_advance(0x1FF);
    CHECK(c.rises[1] == 0u && mtime() == 0x1000000FFull);
    kw_sim_time_advance(1);
    CHECK(c.rises[1] == 1u && kw_sim_irq_level(9) == 1 && mtime() == 0x100000100ull);
    /* Low word first: the new low word with the old high one lies in the past, and the interrupt comes too early.
     * 하위 워드를 먼저 쓰면 새 하위 워드와 이전 상위 워드를 합친 값이 과거를 가리켜 인터럽트가 너무 일찍 발생한다. */
    wr(cmp, 0xFFFFFFFFu);
    wr(cmp + 4u, 1);
    c.rises[1] = 0;
    wr(cmp, 0x10u);
    wr(cmp + 4u, 2);
    CHECK(c.rises[1] == 1u && !clint_model_mtip(&c, 1));
    wr(CLINT_MODEL_MSIP(1), 1);
    CHECK(kw_sim_irq_level(13) == 1 && kw_sim_irq_level(12) == 0 && rd(CLINT_MODEL_MSIP(1)) == 1u && rd(CLINT_MODEL_MSIP(0)) == 0u);
    wr(CLINT_MODEL_MSIP(1), 0xFFFFFFFEu);
    CHECK(kw_sim_irq_level(13) == 0 && broken(0));
    wr(CLINT_MODEL_MSIP(2), 1);                                 /* there is no hart 2 / hart 2가 없다. */
    CHECK(broken(1));
    (void)rd(CLINT_MODEL_MTIMECMP(2));
    CHECK(broken(1));
}

int main(void)
{
    CHECK(xtimer_model_desc.size == sizeof x && xtimer_model_desc.ops == &xtimer_model_ops);
    test_xtimer();
    test_systick();
    test_clint();
    CHECK(kw_sim_violations == 0u);
    if (failures != 0)
        printf("last violation: %s\n", kw_sim_last_violation());
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

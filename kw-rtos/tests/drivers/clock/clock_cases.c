/* Cases of class clock and driver clk_reg: see clock_cases.h.
 * clock 클래스와 clk_reg 드라이버의 테스트 케이스다. clock_cases.h를 참조한다. */
#include <string.h>
#include "clock_cases.h"
#include "clkuser.h"

#define CLK0 (&kw_dev_clk0)
#define CLK1 (&kw_dev_clk1)
#define CLK2 (&kw_dev_clk2)
#define CLK0_OPS KW_API(CLK0, struct kw_clock_ops)
#define MHZ  1000000u

struct clk_reg_model m0, m1, m2;
int regions_mapped;
static const struct kw_sim_region r0 = { KW_DT_CLK0_REG_BASE, KW_DT_CLK0_REG_SIZE, &clk_reg_model_ops, &m0, "clk0" };
static const struct kw_sim_region r1 = { KW_DT_CLK1_REG_BASE, KW_DT_CLK1_REG_SIZE, &clk_reg_model_ops, &m1, "clk1" };
static const struct kw_sim_region r2 = { KW_DT_CLK2_REG_BASE, KW_DT_CLK2_REG_SIZE, &clk_reg_model_ops, &m2, "clk2" };

int world_reset(int user_on)
{
    uint32_t i;

    platform_reset();
    clk_reg_model_init(&m0, &kw_sim_host_env, NULL);
    clk_reg_model_init(&m1, &kw_sim_host_env, NULL);
    clk_reg_model_init(&m2, &kw_sim_host_env, NULL);
    if (!regions_mapped)
        CHECK(kw_sim_bus_map(&r0) == KW_OK && kw_sim_bus_map(&r1) == KW_OK && kw_sim_bus_map(&r2) == KW_OK);
    regions_mapped = 1;
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof(struct kw_devstate));
    memset(CLK0->data, 0, sizeof(struct clk_reg_data));
    memset(CLK1->data, 0, sizeof(struct clk_reg_data));
    memset(CLK2->data, 0, sizeof(struct clk_reg_data));
    clkuser_on = user_on;
    CHECK(kw_dev_init(0) == 0);
    platform_start();
    return kw_dev_init(1);
}

/* No enable but those of the controller itself is left, and a disable by one that never enabled the clock is refused.
 * 컨트롤러 자체가 켠 것만 남는다. 클록을 켠 적 없는 쪽의 끄기 요청은 거부된다. */
static int stray_refused(const struct kw_device *dev, uint32_t id, const struct clk_reg_model *m, uint32_t off)
{
    uint32_t count = COUNT(dev, id), gates = clk_reg_model_get(m, off);

    return kw_clkdev_disable(dev, id) == KW_EINVAL && COUNT(dev, id) == count && clk_reg_model_get(m, off) == gates;
}

/* 1 if write number i of the log changed exactly `bits` of register `off`, and to 1 (on) or 0.
 * 로그의 i번째 쓰기가 레지스터 `off`의 `bits`만 정확히 1(켜기) 또는 0으로 바꿨으면 1이다. */
static int wrote(const struct clk_reg_model *m, uint32_t i, uint32_t off, uint32_t bits, int on)
{
    const struct clk_reg_write *w = &m->log[i];

    return i < m->nwrite && w->off == off && (w->old ^ w->val) == bits && (w->val & bits) == (on ? bits : 0u);
}

/* 1 if the registers and the counts of clk0 are those after a probe without users.
 * clk0의 레지스터와 카운트가 사용자 없이 probe한 직후와 같으면 1이다. */
static int clk0_at_rest(void)
{
    uint32_t i, others = 0;

    for (i = 1; i < ROW(CLK0)->num_clocks; i++)
        others += COUNT(CLK0, i);
    return others == 0u && COUNT(CLK0, 0) == 1u && clk_reg_model_get(&m0, GATES) == 0u &&
           clk_reg_model_get(&m0, GATES_LOW) == KW_BIT(2) && clk_reg_model_get(&m0, GATES_32K) == 0u &&
           !clk_reg_model_bit(&m0, SPI_MUX_DIV, 8);
}

/* The active-low gate is closed in a chip whose clocks are all off.
 * 모든 클록이 꺼진 칩에서 저레벨 활성 게이트는 닫혀 있다. */
static void close_low_gate(void)
{
    clk_reg_model_set(&m0, GATES_LOW, KW_BIT(2));
}

void test_probe(void)
{
    CHECK(world_reset(0) == 0);
    CHECK(kw_dev_is_ready(CLK0) && kw_dev_is_ready(CLK1) && kw_dev_is_ready(CLK2) && kw_dev_is_ready(&kw_dev_user0));
    CHECK(m0.nwrite == 0u && COUNT(CLK0, 0) == 1u);         /* the critical clock 0 has no gate, clock 3 no mux-select
                                                             * 필수 클록 0에는 게이트가 없고 클록 3에는 mux-select가 없다. */
    close_low_gate();
    CHECK(clk0_at_rest());
    CHECK(ROW(CLK0)->num_clocks == 9u && ROW(CLK0)->clocks[5].used == 0u && CLK_REG_CLOCKS_MAX == 9u);
    CHECK(m2.nwrite == 1u && m2.log[0].off == 0x20u && m2.log[0].val == 2u << 30);
    CHECK(kw_sim_violations == 0u);
}

void test_enable_counts(void)
{
    CHECK(world_reset(0) == 0);
    CHECK(kw_clkdev_enable(CLK0, 1) == KW_OK && clk_reg_model_get(&m0, GATES) == KW_BIT(1));
    CHECK(kw_clkdev_enable(CLK0, 1) == KW_OK && m0.nwrite == 1u);
    CHECK(kw_clkdev_disable(CLK0, 1) == KW_OK && clk_reg_model_get(&m0, GATES) == KW_BIT(1));
    CHECK(kw_clkdev_disable(CLK0, 1) == KW_OK && clk_reg_model_get(&m0, GATES) == 0u && m0.nwrite == 2u);
    CHECK(kw_clkdev_disable(CLK0, 1) == KW_EINVAL && COUNT(CLK0, 1) == 0u && COUNT(CLK0, 0) == 1u && m0.nwrite == 2u);
    CHECK(kw_clkdev_enable(CLK0, 4) == KW_OK && COUNT(CLK0, 4) == 1u && m0.nwrite == 2u);      /* no gate: counted only
         * 게이트가 없어 횟수만 센다. */
    CHECK(kw_clkdev_disable(CLK0, 4) == KW_OK && COUNT(CLK0, 4) == 0u && m0.nwrite == 2u);
    CHECK(kw_sim_violations == 0u);
}

void test_active_low(void)
{
    CHECK(world_reset(0) == 0);
    close_low_gate();
    CHECK(kw_clkdev_enable(CLK0, 2) == KW_OK && clk_reg_model_get(&m0, GATES_LOW) == 0u);
    CHECK(kw_clkdev_disable(CLK0, 2) == KW_OK && clk_reg_model_get(&m0, GATES_LOW) == KW_BIT(2));
    CHECK(clk0_at_rest() && kw_sim_violations == 0u);
}

void test_parents_first(void)
{
    CHECK(world_reset(0) == 0);
    CHECK(kw_clkdev_enable(CLK0, 6) == KW_OK && m0.nwrite == 2u);
    CHECK(wrote(&m0, 0, GATES, KW_BIT(3), 1) && wrote(&m0, 1, GATES, KW_BIT(6), 1));
    CHECK(kw_clkdev_disable(CLK0, 6) == KW_OK && m0.nwrite == 4u);
    CHECK(wrote(&m0, 2, GATES, KW_BIT(6), 0) && wrote(&m0, 3, GATES, KW_BIT(3), 0));
    CHECK(kw_sim_violations == 0u);
}

void test_shared_parent(void)
{
    CHECK(world_reset(0) == 0);
    CHECK(kw_clkdev_enable(CLK0, 1) == KW_OK && kw_clkdev_enable(CLK0, 6) == KW_OK && COUNT(CLK0, 0) == 3u);
    CHECK(kw_clkdev_disable(CLK0, 6) == KW_OK);
    CHECK(clk_reg_model_get(&m0, GATES) == KW_BIT(1) && COUNT(CLK0, 0) == 2u);      /* the floor and clock 1
         * 최소 유지 횟수와 클록 1 */
    CHECK(kw_clkdev_enable(CLK0, 6) == KW_OK && kw_clkdev_enable(CLK0, 8) == KW_OK && COUNT(CLK0, 3) == 2u);
    CHECK(kw_clkdev_disable(CLK0, 6) == KW_OK && clk_reg_model_bit(&m0, GATES, 3) == 1);        /* clock 8 needs it
         * 클록 8에 필요하다. */
    CHECK(kw_clkdev_disable(CLK0, 8) == KW_OK && clk_reg_model_get(&m0, GATES) == KW_BIT(1));
    close_low_gate();
    CHECK(kw_clkdev_disable(CLK0, 1) == KW_OK && clk0_at_rest() && kw_sim_violations == 0u);
}

void test_critical_behind_shared_gate(void)
{
    CHECK(world_reset(0) == 0);
    CHECK(wrote(&m1, 0, 0x10, KW_BIT(2), 1) && wrote(&m1, 1, 0x10, KW_BIT(0), 1) && clk_reg_model_get(&m1, 0x10) == 5u);
    CHECK(COUNT(CLK1, 0) == 1u && COUNT(CLK1, 1) == 0u && COUNT(CLK1, 2) == 1u);
    CHECK(kw_clkdev_enable(CLK1, 1) == KW_OK && kw_clkdev_disable(CLK1, 1) == KW_OK);
    CHECK(clk_reg_model_get(&m1, 0x10) == (KW_BIT(2) | KW_BIT(0)));
    CHECK(COUNT(CLK1, 0) == 1u && COUNT(CLK1, 1) == 0u && COUNT(CLK1, 2) == 1u);
    CHECK(kw_clkdev_disable(CLK1, 0) == KW_EINVAL);                                 /* by one that never enabled it
         * 한 번도 켜지 않은 쪽에서 요청한다. */
    CHECK(COUNT(CLK1, 0) == 1u && COUNT(CLK1, 2) == 1u && clk_reg_model_get(&m1, 0x10) == (KW_BIT(2) | KW_BIT(0)));
    CHECK(kw_clkdev_enable(CLK1, 0) == KW_OK && kw_clkdev_disable(CLK1, 0) == KW_OK && COUNT(CLK1, 0) == 1u);
    CHECK(kw_sim_violations == 0u);
}

/* A disable too many of a clock that runs only because another one is behind it.
 * 뒤에 다른 클록이 있어서만 동작 중인 클록을 한 번 더 끄려 한다. */
void test_stray_disable(void)
{
    CHECK(world_reset(0) == 0);
    CHECK(kw_clkdev_enable(CLK0, 6) == KW_OK && clk_reg_model_get(&m0, GATES) == (KW_BIT(3) | KW_BIT(6)));
    CHECK(stray_refused(CLK0, 3, &m0, GATES) && stray_refused(CLK0, 0, &m0, GATES));
    CHECK(kw_clkdev_enable(CLK0, 3) == KW_OK && COUNT(CLK0, 3) == 2u && kw_clkdev_disable(CLK0, 3) == KW_OK);
    CHECK(stray_refused(CLK0, 3, &m0, GATES) && COUNT(CLK0, 3) == 1u && COUNT(CLK0, 0) == 2u);
    CHECK(kw_clkdev_disable(CLK0, 6) == KW_OK && clk_reg_model_get(&m0, GATES) == 0u);
    CHECK(kw_clkdev_enable(CLK0, 6) == KW_OK && kw_clkdev_disable(CLK0, 6) == KW_OK);
    close_low_gate();
    CHECK(clk0_at_rest());
    CHECK(stray_refused(CLK1, 2, &m1, 0x10) && stray_refused(CLK1, 0, &m1, 0x10));      /* clock 2 feeds the critical clock 0
         * 클록 2가 필수 클록 0에 입력을 공급한다. */
    CHECK(kw_clkdev_enable(CLK1, 2) == KW_OK && kw_clkdev_disable(CLK1, 2) == KW_OK && stray_refused(CLK1, 2, &m1, 0x10));
    CHECK(clk_reg_model_get(&m1, 0x10) == (KW_BIT(2) | KW_BIT(0)) && kw_sim_violations == 0u);
}

void test_rates(void)
{
    uint32_t v;

    CHECK(world_reset(0) == 0);
    CHECK(kw_clkdev_get_rate(CLK0, 0) == 24u * MHZ && kw_clkdev_get_rate(CLK0, 1) == 24u * MHZ);
    clk_reg_model_set(&m0, BUS_DIV, 2);
    CHECK(kw_clkdev_get_rate(CLK0, 1) == 8u * MHZ && kw_clkdev_get_rate(CLK0, 2) == 8u * MHZ);
    clk_reg_model_set(&m0, BUS_DIV, 0xFFFFFFF2u);                                   /* the other bits are not its own
         * 다른 비트는 이 클록의 것이 아니다. */
    CHECK(kw_clkdev_get_rate(CLK0, 0) == 8u * MHZ);
    clk_reg_model_set(&m0, SPI_MUX_DIV, MUX_INPUT | 3u);
    CHECK(kw_clkdev_get_rate(CLK0, 3) == 3u * MHZ && kw_clkdev_get_rate(CLK0, 6) == 3u * MHZ);
    clk_reg_model_set(&m0, SPI_MUX_DIV, 3u);
    CHECK(kw_clkdev_get_rate(CLK0, 3) == 1u * MHZ);
    CHECK(kw_clkdev_get_rate(CLK0, 4) == 8u * MHZ);                                 /* one-based field 0: undivided
         * 1부터 세는 필드에서 0이면 분주하지 않는다. */
    for (v = 1; v < 16u; v++) {
        clk_reg_model_set(&m0, DIV4, v << 8 | 0xF0FFu);
        CHECK(kw_clkdev_get_rate(CLK0, 4) == 8u * MHZ / v);
    }
    clk_reg_model_set(&m2, 0x24, 0xFFFF0000u);                                      /* clk2 has clock 6 of clk0 as input
         * clk2는 clk0의 클록 6을 입력으로 쓴다. */
    CHECK(kw_clkdev_get_rate(CLK2, 0) == 1u * MHZ && kw_clkdev_get_rate(CLK2, 2) == 15u);
    CHECK(m0.nwrite == 0u && m2.nwrite == 1u && kw_sim_violations == 0u);           /* a question changes nothing
         * 조회로는 아무것도 바뀌지 않는다. */
}

void test_set_rate(void)
{
    uint32_t hz, p, got, old;

    CHECK(world_reset(0) == 0);
    clk_reg_model_set(&m0, SPI_MUX_DIV, 0xFFFFFE18u);                               /* mux on the input, foreign bits
         * 입력의 mux와 다른 용도의 비트 */
    old = clk_reg_model_get(&m0, SPI_MUX_DIV);
    CHECK(kw_clkdev_set_rate(CLK0, 3, 5u * MHZ) == KW_OK && kw_clkdev_get_rate(CLK0, 3) == 3u * MHZ);
    CHECK(clk_reg_model_get(&m0, SPI_MUX_DIV) == (old | 3u));
    CHECK(kw_clkdev_set_rate(CLK0, 3, 100) == KW_EINVAL && clk_reg_model_get(&m0, SPI_MUX_DIV) == (old | 3u));
    CHECK(kw_clkdev_set_rate(CLK0, 3, 24u * MHZ / 128u) == KW_OK && (clk_reg_model_get(&m0, SPI_MUX_DIV) & 7u) == 7u);
    CHECK(kw_clkdev_set_rate(CLK0, 3, 24u * MHZ / 128u - 1u) == KW_EINVAL);
    CHECK(kw_clkdev_set_rate(CLK0, 1, MHZ) == KW_ENOTSUP);
    CHECK(kw_clkdev_set_rate(CLK0, 0, 0) == KW_EINVAL && kw_clkdev_set_rate(CLK0, 5, MHZ) == KW_EINVAL);
    clk_reg_model_set(&m0, BUS_DIV, 9);
    CHECK(kw_clkdev_set_rate(CLK0, 0, 0xFFFFFFFFu) == KW_OK && clk_reg_model_get(&m0, BUS_DIV) == 0u);
    CHECK(kw_clkdev_set_rate(CLK0, 0, 24u * MHZ) == KW_OK && clk_reg_model_get(&m0, BUS_DIV) == 0u);
    CHECK(kw_clkdev_set_rate(CLK0, 0, 24u * MHZ - 1u) == KW_OK && clk_reg_model_get(&m0, BUS_DIV) == 1u);
    CHECK(kw_clkdev_set_rate(CLK0, 0, 24u * MHZ / 16u) == KW_OK && clk_reg_model_get(&m0, BUS_DIV) == 15u);
    CHECK(kw_clkdev_set_rate(CLK0, 0, 24u * MHZ / 16u - 1u) == KW_EINVAL);
    /* every request: the highest rate that is not above it, and refused only below the lowest one
     * 모든 요청에 대해 요청값 이하의 최고 속도를 고른다. 최저 속도보다 낮을 때만 거부한다. */
    clk_reg_model_set(&m0, BUS_DIV, 0);
    p = kw_clkdev_get_rate(CLK0, 0);
    for (hz = p / 15u - 20000u; hz < p + 100000u; hz += 7919u) {
        uint32_t d, best = 0;

        for (d = 1; d <= 15u && best == 0u; d++)
            best = p / d <= hz ? p / d : 0u;
        old = clk_reg_model_get(&m0, DIV4);
        got = kw_clkdev_set_rate(CLK0, 4, hz) == KW_OK ? kw_clkdev_get_rate(CLK0, 4) : 0u;
        if (got != best || (best == 0u && clk_reg_model_get(&m0, DIV4) != old))
            break;
    }
    CHECK(hz >= p + 100000u);
    CHECK(kw_clkdev_set_rate(CLK0, 4, p) == KW_OK && (clk_reg_model_get(&m0, DIV4) & 0xF00u) == 0x100u);
    /* a 16-bit divider behind clock 3 of clk0, which runs at 187,500 Hz now
     * 현재 187,500 Hz로 동작하는 clk0의 클록 3 뒤에 있는 16비트 분주기 */
    CHECK(kw_clkdev_set_rate(CLK2, 2, 3) == KW_OK && clk_reg_model_get(&m2, 0x24) == 62499u << 16);
    CHECK(kw_clkdev_set_rate(CLK2, 2, 2) == KW_EINVAL && clk_reg_model_get(&m2, 0x24) == 62499u << 16);
    CHECK(kw_sim_violations == 0u);
}

void test_missing_clocks(void)
{
    uint32_t i;
    static const uint32_t none[] = { 5, 9, 99, 254, 255, 256, 261, 0xFFFFFFFFu };

    CHECK(world_reset(0) == 0);
    for (i = 0; i < sizeof none / sizeof none[0]; i++) {
        CHECK(kw_clkdev_enable(CLK0, none[i]) == KW_EINVAL && kw_clkdev_disable(CLK0, none[i]) == KW_EINVAL);
        CHECK(kw_clkdev_get_rate(CLK0, none[i]) == 0u && kw_clkdev_set_rate(CLK0, none[i], MHZ) == KW_EINVAL);
    }
    close_low_gate();
    CHECK(clk0_at_rest() && m0.nwrite == 0u && m0.nread == 0u && kw_sim_violations == 0u);
}

void test_count_limit(void)
{
    uint32_t i, ok = 0;

    CHECK(world_reset(0) == 0);
    for (i = 0; i < 254u; i++)                                  /* clock 0 has its floor already: 255
                                                                 * 클록 0은 최소 유지 횟수가 이미 있어 합계가 255가 된다. */
        ok += kw_clkdev_enable(CLK0, 1) == KW_OK;
    CHECK(ok == 254u && COUNT(CLK0, 1) == 254u && COUNT(CLK0, 0) == 255u);
    CHECK(kw_clkdev_enable(CLK0, 1) == KW_EBUSY && COUNT(CLK0, 1) == 254u && COUNT(CLK0, 0) == 255u);
    CHECK(kw_clkdev_enable(CLK0, 6) == KW_EBUSY && COUNT(CLK0, 6) == 0u && COUNT(CLK0, 3) == 0u);
    CHECK(clk_reg_model_get(&m0, GATES) == KW_BIT(1));          /* no gate opened for nothing / 불필요하게 열린 게이트가 없다. */
    CHECK(kw_clkdev_enable(CLK2, 0) == KW_EBUSY && COUNT(CLK2, 0) == 0u && clk_reg_model_get(&m2, 0) == 0u);
    for (i = 0; i < 254u; i++)
        ok -= kw_clkdev_disable(CLK0, 1) == KW_OK;
    close_low_gate();
    CHECK(ok == 0u && clk0_at_rest());
    /* clk2 refuses: the enable of its input goes back to clk0
     * clk2가 거부하면 clk0에서 입력을 켠 동작도 되돌린다. */
    ((struct clk_reg_data *)CLK2->data)->count[0] = 255u;
    CHECK(kw_clkdev_enable(CLK2, 0) == KW_EBUSY && clk0_at_rest());
    CHECK(kw_sim_violations == 0u);
}

void test_fixed_clock(void)
{
    const struct kw_clk_ref fixed = { NULL, 24000000u }, none = { NULL, 0u };
    uint64_t before;

    CHECK(world_reset(0) == 0);
    before = kw_sim_access_count();
    CHECK(kw_clk_enable(&fixed) == KW_OK && kw_clk_get_rate(&fixed) == 24000000u && kw_clk_disable(&fixed) == KW_OK);
    CHECK(kw_clk_disable(&fixed) == KW_OK);                     /* not counted / 횟수에 포함하지 않는다. */
    CHECK(kw_clk_set_rate(&fixed, 24000000u) == KW_OK && kw_clk_set_rate(&fixed, 23999999u) == KW_ENOTSUP);
    CHECK(kw_clk_enable(&none) == KW_OK && kw_clk_get_rate(&none) == 0u);
    CHECK(kw_sim_access_count() == before);
    /* the same calls on a reference to a controller
     * 컨트롤러 참조로 같은 함수를 호출한다. */
    {
        const struct kw_clk_ref c4 = { CLK0, 4 };

        CHECK(kw_clk_enable(&c4) == KW_OK && COUNT(CLK0, 4) == 1u);
        CHECK(kw_clk_set_rate(&c4, 6u * MHZ) == KW_OK && kw_clk_get_rate(&c4) == 6u * MHZ);
        CHECK(kw_clk_disable(&c4) == KW_OK && kw_clk_disable(&c4) == KW_EINVAL && COUNT(CLK0, 4) == 0u);
    }
    CHECK(kw_sim_violations == 0u);
}

void test_second_input(void)
{
    CHECK(world_reset(0) == 0);
    CHECK(kw_clkdev_get_rate(CLK0, 7) == 32768u);
    CHECK(kw_clkdev_enable(CLK0, 7) == KW_OK && clk_reg_model_get(&m0, GATES_32K) == KW_BIT(31) && COUNT(CLK0, 0) == 1u);
    CHECK(kw_clkdev_disable(CLK0, 7) == KW_OK && clk_reg_model_get(&m0, GATES_32K) == 0u);
    /* the four parents of clock 1 of clk2: input 0, clock 0, input 1, clock 2
     * clk2의 클록 1에 연결된 네 상위 클록은 입력 0, 클록 0, 입력 1, 클록 2다. */
    CHECK(kw_clkdev_get_rate(CLK2, 1) == 32768u);               /* the parent that kw,mux-select chose
                                                                 * kw,mux-select가 고른 상위 클록 */
    clk_reg_model_set(&m2, 0x24, 2u << 16);
    clk_reg_model_set(&m2, 0x20, 0);
    CHECK(kw_clkdev_get_rate(CLK2, 1) == 24u * MHZ);
    clk_reg_model_set(&m2, 0x20, 3u << 30);
    CHECK(kw_clkdev_get_rate(CLK2, 1) == 8u * MHZ);
    clk_reg_model_set(&m2, 0x20, 1u << 30);
    CHECK(kw_clkdev_enable(CLK2, 1) == KW_OK && clk_reg_model_get(&m2, 0) == 3u && COUNT(CLK2, 0) == 1u);
    CHECK(kw_clkdev_disable(CLK2, 1) == KW_OK && clk_reg_model_get(&m2, 0) == 0u);
    CHECK(kw_sim_violations == 0u);
}

void test_controller_behind_controller(void)
{
    CHECK(world_reset(1) == 0);                                 /* user0 needs clk2:0 <- clk0:6 <- clk0:3 <- clk0:0
                                                                 * user0에는 clk2:0 <- clk0:6 <- clk0:3 <- clk0:0이 필요하다. */
    CHECK(clk_reg_model_get(&m0, GATES) == (KW_BIT(3) | KW_BIT(6)) && clk_reg_model_get(&m2, 0) == 1u);
    CHECK(COUNT(CLK0, 6) == 1u && COUNT(CLK0, 3) == 1u && COUNT(CLK0, 0) == 2u && COUNT(CLK2, 0) == 1u);
    CHECK(kw_clkdev_enable(CLK2, 2) == KW_OK && COUNT(CLK0, 6) == 2u && COUNT(CLK2, 0) == 2u);  /* one per enable
         * 활성화할 때마다 하나씩 */
    CHECK(kw_clkdev_disable(CLK2, 2) == KW_OK && COUNT(CLK0, 6) == 1u && clk_reg_model_get(&m2, 0) == 1u);
    CHECK(kw_pm_suspend() == KW_OK);
    close_low_gate();
    CHECK(clk0_at_rest() && clk_reg_model_get(&m2, 0) == 0u && COUNT(CLK2, 0) == 0u);
    CHECK(kw_pm_resume() == 0);
    CHECK(clk_reg_model_get(&m0, GATES) == (KW_BIT(3) | KW_BIT(6)) && clk_reg_model_get(&m2, 0) == 1u);
    CHECK(COUNT(CLK0, 6) == 1u && COUNT(CLK0, 0) == 2u && COUNT(CLK2, 0) == 1u && kw_sim_violations == 0u);
}

/* The chip loses all registers while it is suspended.
 * 칩이 중단되는 동안 모든 레지스터 값이 사라진다. */
void test_resume(void)
{
    CHECK(world_reset(0) == 0);
    CHECK(kw_clkdev_enable(CLK0, 6) == KW_OK && kw_clkdev_enable(CLK0, 2) == KW_OK && kw_clkdev_enable(CLK0, 7) == KW_OK);
    CHECK(kw_clkdev_set_rate(CLK0, 0, 8u * MHZ) == KW_OK);
    CHECK(kw_clkdev_enable(CLK2, 1) == KW_OK && clk_reg_model_get(&m2, 0) == 2u);              /* behind its mux: input 1
         * mux 뒤의 입력 1 */
    CHECK(kw_pm_suspend() == KW_OK && !kw_dev_is_ready(CLK0));
    clk_reg_model_init(&m0, &kw_sim_host_env, NULL);
    clk_reg_model_init(&m1, &kw_sim_host_env, NULL);
    clk_reg_model_init(&m2, &kw_sim_host_env, NULL);
    close_low_gate();
    CHECK(kw_pm_resume() == 0 && kw_dev_is_ready(CLK0));
    CHECK(clk_reg_model_get(&m0, GATES) == (KW_BIT(3) | KW_BIT(6)) && clk_reg_model_get(&m0, GATES_LOW) == 0u);
    CHECK(clk_reg_model_get(&m0, GATES_32K) == KW_BIT(31) && COUNT(CLK0, 0) == 3u && COUNT(CLK0, 6) == 1u);
    CHECK(clk_reg_model_get(&m0, BUS_DIV) == 0u);               /* the owner of a rate programs it again, not the controller
                                                                 * 속도 설정은 해당 속도의 소유자가 다시 한다. 컨트롤러가 맡지
                                                                 * 않는다. */
    CHECK(clk_reg_model_get(&m1, 0x10) == (KW_BIT(2) | KW_BIT(0)) && COUNT(CLK1, 0) == 1u && COUNT(CLK1, 2) == 1u);
    CHECK(wrote(&m1, 0, 0x10, KW_BIT(2), 1) && wrote(&m1, 1, 0x10, KW_BIT(0), 1));              /* parents first
         * 상위 클록부터 처리한다. */
    CHECK(clk_reg_model_get(&m2, 0x20) == 2u << 30 && clk_reg_model_get(&m2, 0) == 2u);        /* also of a clock in use
         * 사용 중인 클록도 포함한다. */
    CHECK(kw_clkdev_get_rate(CLK2, 1) == 32768u && COUNT(CLK2, 0) == 0u && COUNT(CLK2, 1) == 1u && COUNT(CLK2, 2) == 0u);
    CHECK(kw_clkdev_disable(CLK2, 1) == KW_OK && clk_reg_model_get(&m2, 0) == 0u);
    CHECK(kw_clkdev_disable(CLK0, 6) == KW_OK && kw_clkdev_disable(CLK0, 2) == KW_OK && kw_clkdev_disable(CLK0, 7) == KW_OK);
    CHECK(clk0_at_rest() && kw_sim_violations == 0u);
}

void test_not_ready(void)
{
    uint64_t before;

    CHECK(world_reset(0) == 0);
    CHECK(kw_clkdev_enable(CLK0, 1) == KW_OK && kw_pm_suspend() == KW_OK);
    before = kw_sim_access_count();                             /* the registers may have no power
                                                                 * 레지스터에 전원이 없을 수 있다. */
    CHECK(kw_clkdev_enable(CLK0, 3) == KW_ENODEV && kw_clkdev_disable(CLK0, 1) == KW_ENODEV);
    CHECK(kw_clkdev_get_rate(CLK0, 3) == 0u && kw_clkdev_set_rate(CLK0, 3, MHZ) == KW_ENODEV);
    CHECK(kw_sim_access_count() == before && COUNT(CLK0, 1) == 1u && COUNT(CLK0, 0) == 2u);
    CHECK(kw_pm_resume() == 0 && kw_clkdev_disable(CLK0, 1) == KW_OK && kw_sim_violations == 0u);
}

void test_masked(void)
{
    uint32_t key;

    CHECK(world_reset(0) == 0);
    key = kw_irq_lock();
    CHECK(kw_clkdev_enable(CLK2, 0) == KW_OK && kw_clkdev_set_rate(CLK0, 3, 6u * MHZ) == KW_OK);
    CHECK(kw_clkdev_get_rate(CLK2, 0) == 6u * MHZ && kw_clkdev_disable(CLK2, 0) == KW_OK);
    kw_irq_unlock(key);
    close_low_gate();
    CHECK(clk0_at_rest() && kw_sim_violations == 0u);
}

/* ---- an interrupt handler that uses the same registers, behind every access of an operation ----------------------------
 * 연산이 레지스터에 접근할 때마다 직후에 같은 레지스터를 쓰는 인터럽트 핸들러를 실행한다. */
static uint32_t handled, handler_errors;
static int clocks_on;                           /* the state in which the handler has left clocks 1 and 8
                                                 * 핸들러가 남긴 클록 1과 8의 상태 */

/* Switches clocks 1 and 8 the other way. Their gates share registers with those and the divider that the test writes: a write
 * back of an old value undoes the change.
 * 클록 1과 8을 반대 상태로 바꾼다. 두 게이트가 테스트에서 쓰는 게이트 및 분주기와 레지스터를 공유하므로 이전 값을 다시 쓰면
 * 변경이 취소된다. */
static void clock_handler(void)
{
    int (*fn)(const struct kw_device *dev, uint32_t id) = clocks_on ? CLK0_OPS->disable : CLK0_OPS->enable;

    if (fn(CLK0, 1) != KW_OK || fn(CLK0, 8) != KW_OK)
        (void)__atomic_add_fetch(&handler_errors, 1u, __ATOMIC_SEQ_CST);
    clocks_on = !clocks_on;
    (void)__atomic_add_fetch(&handled, 1u, __ATOMIC_SEQ_CST);
}

static void raise(void *arg)
{
    (void)arg;
    kw_sim_irq_raise(KW_DT_USER0_IRQ);
}

void test_handler_everywhere(void)
{
    uint32_t n, left, wrong = 0;

    CHECK(world_reset(0) == 0);
    clkuser_handler = clock_handler;
    handled = handler_errors = 0;
    clocks_on = 0;
    for (n = 2; n < 50u; n++) {                                 /* every place twice: once it switches on, once off
                                                                 * 각 위치에서 두 번씩, 한 번은 켜고 한 번은 끈다. */
        kw_sim_at_access(n / 2u, raise, NULL);
        wrong += kw_clkdev_enable(CLK0, 6) != KW_OK;
        wrong += (clk_reg_model_get(&m0, GATES) & (KW_BIT(3) | KW_BIT(6))) != (KW_BIT(3) | KW_BIT(6));
        wrong += kw_clkdev_set_rate(CLK0, 3, 3u * MHZ) != KW_OK;
        wrong += (clk_reg_model_get(&m0, SPI_MUX_DIV) & 7u) != 3u;
        wrong += kw_clkdev_disable(CLK0, 6) != KW_OK;
        for (left = 2000; __atomic_load_n(&handled, __ATOMIC_SEQ_CST) == 0u && left != 0u; left--) {
            (void)kw_reg_read32(KW_DT_CLK0_REG_BASE);           /* the last places lie behind the sequence
                                                                 * 마지막 위치들은 작업 순서가 끝난 뒤에 있다. */
            if (left < 1900u)
                (void)kw_thread_sleep(1);
        }
        wrong += __atomic_exchange_n(&handled, 0u, __ATOMIC_SEQ_CST) != 1u;
        wrong += clk_reg_model_get(&m0, GATES) != (clocks_on ? KW_BIT(1) | KW_BIT(3) : 0u);
        wrong += clk_reg_model_bit(&m0, SPI_MUX_DIV, 8) != clocks_on;
        wrong += COUNT(CLK0, 3) != (uint32_t)clocks_on || COUNT(CLK0, 0) != 1u + 2u * (uint32_t)clocks_on;
        clk_reg_model_set(&m0, SPI_MUX_DIV, clk_reg_model_get(&m0, SPI_MUX_DIV) & ~7u);
    }
    CHECK(wrong == 0u && handler_errors == 0u && kw_sim_violations == 0u);
}

/* ---- the hardware fails at every place of a sequence -------------------------------------------------------------------
 * 작업 순서의 모든 위치에서 하드웨어 오류를 일으킨다. */
static void kill0(void *arg) { (void)arg; clk_reg_model_kill(&m0); }
static void freeze0(void *arg) { (void)arg; clk_reg_model_freeze(&m0); }

void test_dead_and_frozen(void)
{
    uint32_t n, dead, wrong = 0;
    int r[5], i;

    for (dead = 0; dead < 2u; dead++) {
        for (n = 1; n <= 24u; n++) {
            wrong += world_reset(0) != 0;
            kw_sim_at_access(n, dead ? kill0 : freeze0, NULL);
            r[0] = kw_clkdev_enable(CLK0, 6);
            r[1] = kw_clkdev_set_rate(CLK0, 3, 3u * MHZ);
            r[2] = kw_clkdev_disable(CLK0, 6);
            r[3] = kw_pm_suspend();
            r[4] = kw_pm_resume();
            for (i = 0; i < 5; i++)
                wrong += r[i] > 0;
            (void)kw_clkdev_get_rate(CLK0, 6);
            kw_sim_at_access(1, NULL, NULL);
            clk_reg_model_init(&m0, &kw_sim_host_env, NULL);    /* it works again: the lock is free and gates are switched
                                                                 * 다시 동작한다. 잠금이 풀리고 게이트가 전환된다. */
            wrong += kw_clkdev_enable(CLK0, 7) != KW_OK || !clk_reg_model_bit(&m0, GATES_32K, 31);
            wrong += kw_clkdev_disable(CLK0, 7) != KW_OK || clk_reg_model_bit(&m0, GATES_32K, 31);
        }
    }
    CHECK(wrong == 0u && kw_sim_violations == 0u);
}

/* ---- descriptions: a device of its own whose rows the test writes -------------------------------------------------------
 * 구성을 시험하기 위해 테스트가 직접 표의 행을 쓰는 별도 장치를 둔다. */
#define ROW_PLAIN   { .gate_reg = CLK_REG_NO_REG, .div_reg = CLK_REG_NO_REG, .mux_reg = CLK_REG_NO_REG, .parent0 = CLK_REG_PARENT_IN0, \
                      .parent1 = CLK_REG_PARENT_IN0, .parent2 = CLK_REG_PARENT_IN0, .parent3 = CLK_REG_PARENT_IN0, \
                      .mux_sel = CLK_REG_NO_SELECT, .used = 1 }

static struct clk_reg_clocks_row rows[10];
static struct clk_reg_cfg cfg;
static struct clk_reg_data data;
static struct kw_devstate state;
static const struct kw_device kw_test_clock_dev = { &clk_reg_api, &cfg, &data, &state, &kw_drv_clk_reg };
const struct kw_device *const kw_test_extra_device = &kw_test_clock_dev;

static void rows_reset(uint32_t n)
{
    static const struct clk_reg_clocks_row plain = ROW_PLAIN;
    uint32_t i;

    for (i = 0; i < sizeof rows / sizeof rows[0]; i++)
        rows[i] = plain;
    cfg = (struct clk_reg_cfg){ .res = { KW_DT_CLK0_REG_BASE, { NULL, 24000000u } }, .in1 = { NULL, 32768u },
                                .clocks = rows, .num_clocks = (uint16_t)n };
    memset(&data, 0, sizeof data);
    clk_reg_model_init(&m0, &kw_sim_host_env, NULL);
}

static int probe(void)
{
    int r;

    memset(&data, 0, sizeof data);
    state.state = KW_DEV_STARTING;
    r = kw_test_clock_dev.drv->probe(&kw_test_clock_dev);
    state.state = r == KW_OK ? KW_DEV_READY : KW_DEV_FAILED;
    return r;
}

void test_bad_tables(void)
{
    uint32_t i;

    CHECK(world_reset(0) == 0);
    rows_reset(3);
    CHECK(probe() == KW_OK);
    for (i = 0; i < 4u; i++) {                                  /* each of the four parents / 상위 클록 네 개 각각 */
        rows_reset(3);
        *(i == 0u ? &rows[1].parent0 : i == 1u ? &rows[1].parent1 : i == 2u ? &rows[1].parent2 : &rows[1].parent3) = 3;
        CHECK(probe() == KW_EINVAL);                            /* behind the table / 표의 끝 너머 */
        *(i == 0u ? &rows[1].parent0 : i == 1u ? &rows[1].parent1 : i == 2u ? &rows[1].parent2 : &rows[1].parent3) = 2;
        CHECK(probe() == KW_OK);
        rows[2].used = 0;
        CHECK(probe() == KW_EINVAL);                            /* a clock that the chip does not have / 칩에 없는 클록 */
        rows[1].used = 0;
        CHECK(probe() == KW_OK);                                /* what a missing clock says counts for nothing
                                                                 * 없는 클록에 적힌 값은 무시한다. */
    }
    rows_reset(1);
    rows[0].div_reg = 0;
    rows[0].div_width = 6;
    CHECK(probe() == KW_OK);
    rows[0].flags = CLK_REG_CLOCKS_F_DIV_POW2;
    CHECK(probe() == KW_EINVAL);
    rows[0].div_width = 5;
    CHECK(probe() == KW_OK);
    rows_reset(1);
    rows[0].mux_width = 1;
    CHECK(probe() == KW_EINVAL && m0.nwrite == 0u);
    rows[0].mux_reg = 0x40;
    rows[0].mux_sel = 2;
    CHECK(probe() == KW_EINVAL && m0.nwrite == 0u);
    rows[0].mux_sel = 1;
    CHECK(probe() == KW_OK && clk_reg_model_get(&m0, 0x40) == 1u);
    rows_reset(1);
    rows[0].mux_sel = 0;
    CHECK(probe() == KW_EINVAL && m0.nwrite == 0u);
    rows_reset(CLK_REG_CLOCKS_MAX + 1u);
    CHECK(probe() == KW_ENOSPC && kw_sim_violations == 0u);
}

/* The longest chain, the widest divider, critical clocks in any order, a critical clock whose input does not start.
 * 가장 긴 연결, 가장 넓은 분주기, 임의 순서의 필수 클록, 입력이 시작되지 않는 필수 클록을 시험한다. */
void test_chains(void)
{
    static const struct clk_reg_clocks_row plain = ROW_PLAIN;
    uint32_t i;

    CHECK(world_reset(0) == 0);
    rows_reset(9);
    for (i = 0; i < 9u; i++) {
        rows[i].parent0 = (uint8_t)(i == 0u ? CLK_REG_PARENT_IN0 : i - 1u);
        rows[i].gate_reg = 0x30;
        rows[i].gate_bit = (uint8_t)i;
    }
    CHECK(probe() == KW_OK && kw_clkdev_enable(&kw_test_clock_dev, 7) == KW_OK && clk_reg_model_get(&m0, 0x30) == 0xFFu);
    CHECK(kw_clkdev_get_rate(&kw_test_clock_dev, 7) == 24000000u);
    CHECK(kw_clkdev_enable(&kw_test_clock_dev, 8) == KW_EINVAL && kw_clkdev_get_rate(&kw_test_clock_dev, 8) == 0u);         /* nine clocks: too long
         * 클록 아홉 개는 너무 길다. */
    CHECK(kw_clkdev_disable(&kw_test_clock_dev, 7) == KW_OK && clk_reg_model_get(&m0, 0x30) == 0u);
    rows[0].parent0 = 7;                                        /* a ring ends, too / 순환이 있어도 끝난다. */
    CHECK(probe() == KW_OK && kw_clkdev_enable(&kw_test_clock_dev, 3) == KW_EINVAL && clk_reg_model_get(&m0, 0x30) == 0u);
    /* 1 << 31 is the largest divisor of a power of two; a rate of 0 comes out of it
     * 2의 거듭제곱인 분주값 중 가장 큰 1 << 31을 적용하면 속도가 0이 된다. */
    rows_reset(2);
    rows[0].div_reg = 0x34;
    rows[0].div_width = 5;
    rows[0].flags = CLK_REG_CLOCKS_F_DIV_POW2;
    rows[1].parent0 = 0;
    rows[1].div_reg = 0x38;
    rows[1].div_width = 1;
    CHECK(probe() == KW_OK && kw_clkdev_set_rate(&kw_test_clock_dev, 0, 1) == KW_OK && clk_reg_model_get(&m0, 0x34) == 25u);
    clk_reg_model_set(&m0, 0x34, 31);
    CHECK(kw_clkdev_get_rate(&kw_test_clock_dev, 0) == 0u && kw_clkdev_get_rate(&kw_test_clock_dev, 1) == 0u);
    CHECK(kw_clkdev_set_rate(&kw_test_clock_dev, 1, 1) == KW_EINVAL);         /* the parent's rate is unknown
                                                                 * 상위 클록의 속도를 알 수 없다. */
    /* critical: the child has the lower number, both are enabled once by the controller, nobody can close them
     * 필수 클록이다. 하위 클록 번호가 더 낮다. 컨트롤러가 둘 다 한 번씩 켜며 아무도 끌 수 없다. */
    rows_reset(3);
    for (i = 0; i < 3u; i++) {
        rows[i].gate_reg = 0x30;
        rows[i].gate_bit = (uint8_t)i;
        rows[i].flags = i < 2u ? CLK_REG_CLOCKS_F_CRITICAL : 0u;
    }
    rows[0].parent0 = 1;
    rows[2].parent0 = 1;
    CHECK(probe() == KW_OK && clk_reg_model_get(&m0, 0x30) == 3u);
    CHECK(kw_clkdev_disable(&kw_test_clock_dev, 0) == KW_EINVAL && kw_clkdev_disable(&kw_test_clock_dev, 1) == KW_EINVAL);
    CHECK(kw_clkdev_enable(&kw_test_clock_dev, 2) == KW_OK && kw_clkdev_disable(&kw_test_clock_dev, 2) == KW_OK && clk_reg_model_get(&m0, 0x30) == 3u);
    /* the input of a critical clock is a clock that does not exist: the controller fails
     * 필수 클록의 입력이 존재하지 않는 클록이면 컨트롤러가 실패한다. */
    rows[1] = plain;
    rows[1].flags = CLK_REG_CLOCKS_F_CRITICAL;
    cfg.res.clk = (struct kw_clk_ref){ CLK1, 77 };
    CHECK(probe() == KW_EINVAL && kw_clkdev_enable(&kw_test_clock_dev, 2) == KW_ENODEV);
    CHECK(kw_sim_violations == 0u);
}

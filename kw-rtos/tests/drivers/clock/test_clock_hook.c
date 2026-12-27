/* Host test of the clock hook of a board (kw/board_clock.h): an example of a hook on an invented clock tree, started from the
 * reset state and from every kind of tree that an earlier stage can leave. After it the devices find the clocks that the
 * devicetree describes (hook.overlay.dts), whatever was there before.
 *
 * That the reset code calls the hook at every start is tested where machine code runs: emu.kern_hook_*.
 *
 * HOOK_KEEPS_SOURCE: the hook with the defect that the first rule of the header is about. It works once, from the reset
 * state, and stops the CPU at the next start.
 * 보드의 클록 훅(kw/board_clock.h)을 호스트에서 시험한다. 가상 클록 트리의 훅 예제를 리셋 직후와 앞선 단계가 남길 수 있는 모든
 * 트리 상태에서 시작한다. 이전 상태와 관계없이 훅 실행 뒤 장치에는 devicetree(hook.overlay.dts)에 지정한 클록이 보여야 한다.
 * 시작할 때마다 리셋 코드가 훅을 호출하는지는 기계어로 실행하는 emu.kern_hook_*에서 확인한다. HOOK_KEEPS_SOURCE는 헤더의 첫
 * 규칙에 나온 결함이 있는 훅이다. 리셋 상태에서는 한 번 동작하지만 다음 시작에서 CPU를 멈춘다. */
#include <stdio.h>
#include "clk_reg_model.h"
#include "clkuser.h"
#include "clock/clk_reg.h"
#include "devicetree_generated.h"
#include <kw/board_clock.h>
#include <kw/drivers/clock.h>
#include <kw/dtcfg/clkuser.h>
#include <kw/reg.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* The invented registers.
 * 가상 레지스터 */
#define CPU_MUX     0x00u               /* [0] 0 oscillator, 1 PLL / [0]은 0이면 발진기, 1이면 PLL이다. */
#define BUS_DIV     0x04u               /* [3:0] bus = CPU / (value + 1), at most 24 MHz
                                         * [3:0]에서 버스 = CPU / (값 + 1)이며 최대 24 MHz다. */
#define UART        0x08u               /* [4] 0 bus, 1 oscillator; [3:0] divider - 1
                                         * [4]는 0이면 버스, 1이면 발진기다. [3:0]은 분주값 - 1이다. */
#define GATES       0x10u
#define PLL         0x20u               /* output = oscillator x MULT / 출력 = 발진기 x MULT */
#define PLL_EN          KW_BIT(0)       /* change MULT only while it is 0 / 이 값이 0일 때만 MULT를 바꾼다. */
#define PLL_MULT        KW_MASK(12, 8)
#define PLL_LOCK        KW_BIT(31)      /* the hardware sets it when the output is stable
                                         * 출력이 안정되면 하드웨어가 설정한다. */
#define OSC_HZ      12000000u
#define BUS_MAX_HZ  24000000u

/* ---- the hook, as a board writes it -----------------------------------------------------------------------
 * 보드에서 작성하는 방식의 훅 */
static uint32_t hook_calls;

int kw_board_clock_init(void)
{
    const uintptr_t base = KW_DT_CLKC_REG_BASE;
    int r;

    hook_calls++;
#ifndef HOOK_KEEPS_SOURCE
    kw_reg_write32(base + CPU_MUX, 0u);                 /* the oscillator runs in every state of the chip
                                                         * 발진기는 칩의 모든 상태에서 동작한다. */
#endif
    kw_reg_write32(base + PLL, 0u);
    kw_reg_write32(base + PLL, KW_FIELD_PREP(PLL_MULT, KW_CFG_CPU_HZ / OSC_HZ) | PLL_EN);
    r = kw_reg_poll32(base + PLL, PLL_LOCK, PLL_LOCK, 1000u);
    if (r != KW_OK)
        return r;
    kw_reg_write32(base + BUS_DIV, 1u);                 /* before the CPU gets faster / CPU 속도가 올라가기 전 */
    kw_reg_write32(base + UART, KW_BIT(4));
    kw_reg_write32(base + CPU_MUX, 1u);
    return KW_OK;
}

/* ---- the hardware: a PLL that needs time, and what must never happen -----------------------------------------
 * 하드웨어에서 시간이 걸리는 PLL과 절대 일어나면 안 되는 동작 */
static struct clk_reg_model m;
static uint64_t lock_at;
static int locks;                       /* 0: a PLL that never gets stable / 0이면 PLL이 끝내 안정되지 않는다. */
static uint32_t crashes;                /* the CPU ran from a clock that stopped or was changed, or a bus was too fast
                                         * CPU가 쓰던 클록이 멈추거나 바뀌었거나 버스가 너무 빨랐다. */

static uint32_t reg(uint32_t off) { return clk_reg_model_get(&m, off); }

static void hardware(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    uint32_t pll = reg(PLL), hz;

    (void)arg; (void)width;
    if (addr == KW_DT_CLKC_REG_BASE + PLL && is_write) {
        clk_reg_model_set(&m, PLL, value & ~PLL_LOCK);
        lock_at = kw_sim_time_us() + 50u;
    } else if (locks && (pll & PLL_EN) != 0u && kw_sim_time_us() >= lock_at) {
        clk_reg_model_set(&m, PLL, pll | PLL_LOCK);
    }
    if (!is_write)
        return;
    pll = reg(PLL);
    if ((reg(CPU_MUX) & 1u) != 0u && (pll & (PLL_LOCK | PLL_EN)) != (PLL_LOCK | PLL_EN))
        crashes++;
    hz = (reg(CPU_MUX) & 1u) != 0u ? OSC_HZ * KW_FIELD_GET(PLL_MULT, pll) : OSC_HZ;
    if (hz > KW_CFG_CPU_HZ || hz / ((reg(BUS_DIV) & 15u) + 1u) > BUS_MAX_HZ)
        crashes++;
}

/* A start of the chip with these registers: the hook, then the devices.
 * 이 레지스터 값으로 칩을 시작한다. 훅을 먼저 실행하고 장치를 시작한다. */
static void start(uint32_t mux, uint32_t bus_div, uint32_t uart, uint32_t gates, uint32_t pll)
{
    static const struct kw_sim_region region = { KW_DT_CLKC_REG_BASE, KW_DT_CLKC_REG_SIZE, &clk_reg_model_ops, &m, "clkc" };
    const struct kw_clk_ref *uart_clk = &((const struct clkuser_cfg *)kw_dev_user0.cfg)->clk;
    uint32_t i, before = hook_calls;

    kw_sim_bus_reset();
    kw_stub_reset();
    clk_reg_model_init(&m, &kw_sim_host_env, NULL);
    clk_reg_model_set(&m, CPU_MUX, mux);
    clk_reg_model_set(&m, BUS_DIV, bus_div);
    clk_reg_model_set(&m, UART, uart);
    clk_reg_model_set(&m, GATES, gates);
    clk_reg_model_set(&m, PLL, pll);
    CHECK(kw_sim_bus_map(&region) == KW_OK);
    kw_sim_watch(hardware, NULL);
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        *kw_devices[i]->state = (struct kw_devstate){ 0 };
    *(struct clk_reg_data *)kw_dev_clkc.data = (struct clk_reg_data){ 0 };

    CHECK(kw_board_clock_init() == KW_OK && crashes == 0u);
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(&kw_dev_user0));
    CHECK(kw_clkdev_get_rate(&kw_dev_clkc, 0) == KW_CFG_CPU_HZ && kw_clkdev_get_rate(&kw_dev_clkc, 1) == BUS_MAX_HZ);
    CHECK(kw_clk_get_rate(uart_clk) == OSC_HZ && clk_reg_model_bit(&m, GATES, 2));
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0);
    CHECK(kw_clk_get_rate(uart_clk) == OSC_HZ && clk_reg_model_bit(&m, GATES, 2));
    CHECK(hook_calls == before + 1u);                   /* not by kw_pm_resume(): the clocks have stayed on
                                                         * 클록이 계속 켜져 있었으므로 kw_pm_resume()에서는 실행하지 않는다. */
    CHECK(kw_board_clock_init() == KW_OK && crashes == 0u && kw_clk_get_rate(uart_clk) == OSC_HZ);      /* once more / 한 번 더 */
    CHECK(kw_sim_violations == 0u);
}

int main(void)
{
    uint32_t mult, div, uart;

    clkuser_on = 1;
    locks = 1;
    start(0, 0, 0, 0, 0);                               /* the reset state / 리셋 직후 상태 */
    printf("reset state: %d failures\n", failures);
    /* the tree of a loader: any PLL, on or in use, any divider, the UART on any source, all gates open
     * 로더의 클록 트리다. 임의의 PLL이 켜졌거나 사용 중이며 분주값과 UART의 클록 소스도 임의로 정하고 게이트는 모두 연다. */
    for (mult = 1; mult <= 4u && failures == 0; mult++) {
        for (div = 0; div < 16u; div += 3u) {
            for (uart = 0; uart < 32u; uart += 5u) {
                start(0, div, uart, 0xFFFFFFFFu, KW_FIELD_PREP(PLL_MULT, mult) | PLL_EN | PLL_LOCK);
                start(1, div, uart, 0xFFFFFFFFu, KW_FIELD_PREP(PLL_MULT, mult) | PLL_EN | PLL_LOCK);
            }
        }
    }
    /* a PLL that does not start: an error, and the CPU still has a clock
     * 시작하지 않는 PLL은 오류로 처리하되 CPU에는 계속 클록이 공급된다. */
    if (failures == 0) {
        locks = 0;
        CHECK(kw_board_clock_init() == KW_ETIMEOUT && crashes == 0u && reg(CPU_MUX) == 0u);
    }
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

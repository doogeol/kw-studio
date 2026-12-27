/* Host test: one application with the drivers of five classes, on a chip and on what is derived from it (chip.overlay.dts and
 * the overlays beside it). What a chip has is asked from the devicetree; what the driver sees of it comes from there, too:
 * the models are placed and wired by the generated numbers, so this file is the same for all of them.
 * 한 칩과 파생 칩에서 다섯 클래스의 드라이버를 쓰는 애플리케이션 하나를 호스트 테스트한다(chip.overlay.dts와 같은 폴더의
 * 오버레이). 칩의 구성은 devicetree에서 확인하며 드라이버가 보는 정보도 여기서 온다. 생성된 수치로 모델을 배치하고 연결하므로
 * 모든 칩에 같은 파일을 쓴다. */
#include "../serial/serial_bench.h"
#include "clk_reg_model.h"
#include "clock/clk_reg.h"
#include "i2c_regdev_model.h"
#include <kw/dtcfg/clk_reg.h>
#include <kw/dtcfg/xtimer.h>
#include <kw/dtcfg/xuart.h>
#ifdef KW_DT_WDT0_REG_BASE
#include <kw/dtcfg/xwdt.h>
#endif
#include <kw/drivers/clock.h>
#include <kw/drivers/i2c.h>
#include <kw/drivers/timer.h>
#include <kw/drivers/watchdog.h>
#include "xi2c_model.h"
#include "xtimer_model.h"
#include "xwdt_model.h"

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }

#define TARGET 0x2Du                            /* on the I2C bus / I2C 버스에 연결되어 있다. */

static struct clk_reg_model clk;
static struct xuart_model u0;
static struct xi2c_model i2c;
static struct i2c_regdev_model chip;
static struct xtimer_model tim;
#ifdef KW_DT_UART1_REG_BASE
static struct xuart_model u1;
#endif
#ifdef KW_DT_WDT0_REG_BASE
static struct xwdt_model wdt;
#endif
static uint32_t alarms;
static kw_sem_t rung;

/* The row of a clock that a device names.
 * 장치가 지정한 클록의 행 */
static const struct clk_reg_clocks_row *gate_of(const struct kw_clk_ref *c)
{
    CHECK(c->dev == &kw_dev_clkc);
    return &((const struct clk_reg_cfg *)kw_dev_clkc.cfg)->clocks[c->id];
}

static void put(const struct kw_sim_region *r, void (*init)(void *, const struct kw_sim_env *, const struct kw_sim_model_cfg *),
                struct kw_sim_model_cfg cfg)
{
    init(r->model, &kw_sim_host_env, &cfg);
    CHECK(kw_sim_bus_map(r) == KW_OK);
}

static struct kw_sim_model_cfg uart_wires(const struct kw_device *dev, uint32_t line)
{
    const struct clk_reg_clocks_row *g = gate_of(&((const struct xuart_cfg *)dev->cfg)->res.clk);

    return (struct kw_sim_model_cfg){ .irq = { line }, .link = { clk.reg },
                                      .param = { 16, CHIP_HAS_ERRATUM, 8u * g->gate_reg + g->gate_bit } };
}

void kw_test_boot(void)
{
#define REGION(name, NAME, class, m) { KW_DT_##NAME##_REG_BASE, KW_DT_##NAME##_REG_SIZE, &class##_model_ops, &m, name }
    static const struct kw_sim_region r_clk = REGION("clkc", CLKC, clk_reg, clk), r_u0 = REGION("uart0", UART0, xuart, u0),
                                      r_i2c = REGION("i2c0", I2C0, xi2c, i2c), r_tim = REGION("tim0", TIM0, xtimer, tim);
    const struct clk_reg_clocks_row *g = gate_of(&((const struct xtimer_cfg *)kw_dev_tim0.cfg)->res.clk);

    kw_sim_bus_reset();
    kw_sem_init(&rung, 0, 0);
    put(&r_clk, clk_reg_model_init, (struct kw_sim_model_cfg){ 0 });
    put(&r_u0, xuart_model_init, uart_wires(&kw_dev_uart0, KW_DT_UART0_IRQ));
    i2c_regdev_model_init(&chip, &kw_sim_host_env, &(struct kw_sim_model_cfg){ .param = { TARGET } });
    put(&r_i2c, xi2c_model_init, (struct kw_sim_model_cfg){ .irq = { KW_DT_I2C0_IRQ }, .param = { 8000000 }, .link = { &chip } });
    put(&r_tim, xtimer_model_init, (struct kw_sim_model_cfg){ .irq = { KW_DT_TIM0_IRQ }, .link = { &clk },
                                                              .param = { 0, 8000000, g->gate_reg, g->gate_bit } });
#ifdef KW_DT_UART1_REG_BASE
    static const struct kw_sim_region r_u1 = REGION("uart1", UART1, xuart, u1);

    put(&r_u1, xuart_model_init, uart_wires(&kw_dev_uart1, KW_DT_UART1_IRQ));
#endif
#ifdef KW_DT_WDT0_REG_BASE
    static const struct kw_sim_region r_wdt = REGION("wdt0", WDT0, xwdt, wdt);

    g = gate_of(&((const struct xwdt_cfg *)kw_dev_wdt0.cfg)->res.clk);
    put(&r_wdt, xwdt_model_init, (struct kw_sim_model_cfg){ .link = { &clk }, .param = { 1, 0, g->gate_reg, g->gate_bit } });
#endif
    CHECK(kw_dev_init(0) == 0);
    kw_console_puts("boot");
}

/* ---- the application: every device by its name ------------------------------------------------------
 * 애플리케이션은 모든 장치를 이름으로 찾는다. */
static void use_port(const char *name, struct xuart_model *m)
{
    const struct kw_device *dev = kw_dev_find_class(name, KW_CLASS_SERIAL);
    uint8_t b[8] = { 0 };

    CHECK(dev != NULL && kw_serial_write(dev, name, 5) == 5 && kw_serial_flush(dev, 100) == KW_OK);
    CHECK(take_all(m, b, 5) == 5u && memcmp(b, name, 5) == 0);
    CHECK(feed(m, "in", 2) == 2u && kw_serial_read(dev, b, 1, 1000) == 1 && b[0] == 'i');
    CHECK(kw_serial_read(dev, b, 1, 1000) == 1 && b[0] == 'n');
}

static void on_alarm(void *arg)
{
    alarms++;
    (void)kw_sem_give((kw_sem_t *)arg);
}

static void use_all(void)
{
    const struct kw_device *bus = kw_dev_find_class("i2c0", KW_CLASS_I2C), *t = kw_dev_find_class("tim0", KW_CLASS_TIMER);
    const uint8_t out[3] = { 0x10, 0x55, 0xAA };
    uint8_t reg = 0x10, in[2] = { 0 };
    uint32_t begin, before = alarms;

    use_port("uart0", &u0);
    CHECK(bus != NULL && kw_i2c_write(bus, TARGET, out, 3) == KW_OK);
    CHECK(kw_i2c_write_read(bus, TARGET, &reg, 1, in, 2) == KW_OK && in[0] == 0x55u && in[1] == 0xAAu);
    CHECK(kw_i2c_write(bus, TARGET + 1u, out, 1) < 0);          /* nobody is there / 아무도 없다. */
    CHECK(t != NULL && kw_hwtimer_get_freq(t) == 1000000u);
    begin = kw_hwtimer_read(t);
    CHECK(kw_hwtimer_set_alarm(t, begin + 500u, on_alarm, &rung) == KW_OK && kw_sem_take(&rung, 1000) == KW_OK);
    CHECK(alarms == before + 1u && kw_hwtimer_read(t) - begin >= 500u);
#ifdef KW_DT_UART1_REG_BASE
    use_port("uart1", &u1);
#else
    CHECK(kw_dev_find("uart1") == NULL);
#endif
#ifdef KW_DT_WDT0_REG_BASE
    {
        const struct kw_device *w = kw_dev_find_class("wdt0", KW_CLASS_WATCHDOG);

        before = wdt.feeds;
        CHECK(w != NULL && kw_wdt_get_timeout(w) == 4000u && kw_wdt_start(w) == KW_OK && kw_wdt_feed(w) == KW_OK);
        CHECK(kw_wdt_stop(w) == KW_OK && wdt.feeds > before && wdt.expired == 0u);
    }
#else
    CHECK(KW_DT_CLASS_WATCHDOG == 0 && kw_dev_find("wdt0") == NULL);
#endif
}

/* Enables of clocks that somebody holds, without the bus clock, which the controller holds itself.
 * 컨트롤러가 직접 잡는 버스 클록을 빼고 사용자가 잡은 클록의 활성화 상태를 확인한다. */
static uint32_t gates_open(void)
{
    uint32_t reg, n = 0;

    for (reg = 0x10u; reg <= 0x18u; reg += 4u)
        n += (uint32_t)__builtin_popcount(clk_reg_model_get(&clk, reg));
    return n;
}

static void test_chip(void)
{
    const struct clk_reg_cfg *c = kw_dev_clkc.cfg;
    uint32_t id, users = KW_DT_NUM_DEVICES - 1u;                /* every device but the controller has one clock
                                                                 * 컨트롤러를 제외한 각 장치는 클록이 하나씩 있다. */
    uint8_t b[8];

    CHECK(kw_dev_init(1) == 0 && take_all(&u0, b, 4) == 4u && memcmp(b, "boot", 4) == 0);
    CHECK(gates_open() == users);
    use_all();
    CHECK(kw_pm_suspend() == KW_OK && gates_open() == 0u && kw_pm_resume() == 0 && gates_open() == users);
    use_all();
    /* The table of the clocks ends with the last one of the chip, and one that it does not have is refused.
     * 클록 표는 칩의 마지막 클록에서 끝나고 칩에 없는 클록은 거부된다. */
    CHECK(CLOCKS == CLK_REG_CLOCKS_MAX && c->num_clocks == CLOCKS);
    for (id = 0; id <= CLOCKS + 1u; id++) {
        uint32_t there = id < CLOCKS && c->clocks[id].used != 0u;

        CHECK((kw_clkdev_get_rate(&kw_dev_clkc, id) == 8000000u) == there);
        CHECK(kw_clkdev_enable(&kw_dev_clkc, id) == (there ? KW_OK : KW_EINVAL));
        CHECK(kw_clkdev_disable(&kw_dev_clkc, id) == (there ? KW_OK : KW_EINVAL));
    }
    CHECK(gates_open() == users && kw_sim_violations == 0u && kw_irq_spurious == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_chip)
KW_TESTS_END

/* Host test: the same drivers, class and application on a base board and on boards that are derived from it by a
 * devicetree overlay (boards/): a second port with another driver, a chip revision with an erratum, a chip with the port
 * elsewhere, a board without a console.
 * 기본 보드와 devicetree 오버레이(boards/)로 파생된 보드에서 같은 드라이버와 클래스, 애플리케이션을 호스트로 테스트한다.
 * 드라이버가 다른 두 번째 포트, 정오표에 오류가 명시된 칩 리비전, 포트 위치가 다른 칩, 콘솔이 없는 보드가 대상이다. */
#include "serial_bench.h"

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }

#ifdef KW_DT_CONSOLE
static struct xuart_model m0;
#ifdef KW_DT_UART1_REG_BASE
static struct xuart_model m1;
#endif

/* What an application does with a port that it knows by name.
 * 애플리케이션이 이름으로 아는 포트에서 하는 작업 */
static void use(const char *name, struct xuart_model *m)
{
    const struct kw_device *dev = kw_dev_find_class(name, KW_CLASS_SERIAL);
    uint8_t b[40];
    int r;

    CHECK(dev != NULL && kw_dev_is_ready(dev));
    if (dev == NULL)
        return;
    CHECK(kw_serial_write(dev, name, 5) == 5);
    CHECK(take_all(m, b, 5) == 5u && memcmp(b, name, 5) == 0);
    r = kw_serial_flush(dev, 100);
    CHECK(r == KW_OK || (r == KW_ENOTSUP && ((const struct kw_serial_ops *)dev->api)->tx_idle == NULL));
    CHECK(feed(m, "in", 2) == 2 && kw_serial_read(dev, b, 2, 1000) >= 1 && b[0] == 'i');
    while (kw_serial_read(dev, b, sizeof b, 3) > 0) { }
}

static void use_all(void)
{
    use("uart0", &m0);
    CHECK(kw_dev_find("uart0") == KW_DT_CONSOLE);
#ifdef KW_DT_UART1_REG_BASE
    use("uart1", &m1);
    CHECK(kw_dev_uart0.api != kw_dev_uart1.api);
#else
    CHECK(kw_dev_find("uart1") == NULL);
#endif
}

void kw_test_boot(void)
{
    static struct kw_sim_region r[2];
    struct kw_sim_model_cfg cfg = { .irq = { KW_DT_UART0_IRQ }, .param = { 8, CHIP_HAS_ERRATUM, CONSOLE_CLOCK },
                                    .link = { &uclk_on } };

    kw_sim_bus_reset();
    place(&m0, &r[0], &kw_sim_host_env, KW_DT_UART0_REG_BASE, cfg, "uart0");
#ifdef KW_DT_UART1_REG_BASE
    place(&m1, &r[1], &kw_sim_host_env, KW_DT_UART1_REG_BASE, (struct kw_sim_model_cfg){ .irq = { 40 } }, "uart1");
#endif
    CHECK(kw_dev_init(0) == 0);
    kw_console_puts("boot");
}

static void test_ports(void)
{
    uint8_t b[8];

    CHECK(kw_dev_init(1) == 0);
    CHECK(take_all(&m0, b, 4) == 4u && memcmp(b, "boot", 4) == 0);
    use_all();
    CHECK(kw_pm_suspend() == KW_OK && uclk_on == 0u && kw_pm_resume() == 0);
    use_all();
    CHECK(kw_sim_violations == 0u && kw_irq_spurious == 0u);
}
#else
/* No console: every call of kw/console.h is empty, and there is no trace of the class.
 * 콘솔이 없으면 kw/console.h의 모든 호출은 아무 일도 하지 않고 클래스의 흔적도 남지 않는다. */
static void test_ports(void)
{
    kw_console_putc('x');
    kw_console_write("x", 1);
    kw_console_puts("x");
    kw_console_fault_putc(NULL, 'x');
    kw_console_fault_end();
    CHECK(KW_DT_CLASS_SERIAL == 0 && kw_dev_init(0) == 0 && kw_dev_init(1) == 0);
    CHECK(kw_dev_find("uart0") == NULL && kw_sim_access_count() == 0u);
}
#endif

KW_TESTS_BEGIN
    KW_TEST(test_ports)
KW_TESTS_END

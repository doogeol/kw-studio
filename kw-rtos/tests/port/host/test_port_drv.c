/* The items of port_drv on the simulated cores, with a model behind the driver of every class, and with a chip that comes back
 * from a reset.
 * 가상 코어에서 port_drv 항목을 검사한다. 각 클래스의 드라이버 뒤에 모델을 연결하고 리셋 후 다시 기동하는 칩을 쓴다. */
#include "port_host.h"
#include "clk_reg_model.h"
#include "dw_mshc_model.h"
#include "emmc_card_model.h"
#include "i2c_regdev_model.h"
#include "kw_sim_bus.h"
#include "kw_test.h"
#include "nor_chip_model.h"
#include "pl080_model.h"
#include "port_fixture.h"
#include "spmi_bus_model.h"
#include "xspi_model.h"
#include "xspmi_model.h"
#include "xtimer_model.h"
#include "xuart_model.h"
#include "xwdt_model.h"

#define HZ      48000000u
#define CHUNKS  16u

static struct clk_reg_model clk;
static struct xuart_model uart;
static struct xi2c_model i2c;
static struct i2c_regdev_model eeprom;
static struct xspi_model spi;
static struct nor_chip nor;
static struct xspmi_model spmi;
static struct spmi_bus_model wires;
static struct xtimer_model timer;
static struct xwdt_model wdt;
static struct pl080_model dma;
static struct emmc_card card;
static struct dw_mshc_model mshc;
static uint8_t array[4u << 20], pool[CHUNKS * EMMC_CHUNK_BYTES];
static uint32_t bites;

#define MAP(label, name, model) do { \
        static const struct kw_sim_region r = { KW_DT_##label##_REG_BASE, KW_DT_##label##_REG_SIZE, &name##_model_ops, &(model), #label }; \
        CHECK(kw_sim_bus_map(&r) == KW_OK); \
    } while (0)
#define INIT(name, model, ...) name##_init(&(model), &kw_sim_host_env, &(const struct kw_sim_model_cfg){ __VA_ARGS__ })

void kw_test_boot(void)
{
    kw_sim_bus_reset();
    INIT(clk_reg_model, clk, .param = { 0 });
    INIT(xuart_model, uart, .irq = { KW_DT_UART0_IRQ }, .param = { 0, 0, 0, HZ });
    INIT(i2c_regdev_model, eeprom, .param = { PORT_FIX_I2C_ADDR });
    eeprom.reg[PORT_FIX_I2C_REG] = PORT_FIX_I2C_VALUE;
    INIT(xi2c_model, i2c, .irq = { KW_DT_I2C0_IRQ }, .param = { HZ }, .link = { &eeprom });
    INIT(nor_chip, nor, .param = { 0 }, .link = { array });
    INIT(xspi_model, spi, .param = { HZ }, .link = { &nor });
    INIT(spmi_bus_model, wires, .param = { 0 });
    spmi_slave_define(spmi_bus_model_add(&wires, PORT_FIX_SPMI_SID, 0, 0), PORT_FIX_SPMI_REG, PORT_FIX_SPMI_VALUE, 0);
    INIT(xspmi_model, spmi, .irq = { KW_DT_SPMI0_IRQ }, .link = { &wires });
    INIT(xtimer_model, timer, .irq = { KW_DT_TIM0_IRQ }, .param = { 0, HZ });
    INIT(xwdt_model, wdt, .param = { 1 });
    INIT(pl080_model, dma, .irq = { KW_DT_DMA0_IRQ }, .param = { 0x80 });
    emmc_card_fixture(&card, 'A', pool, CHUNKS);
    card.env = &kw_sim_host_env;
    INIT(dw_mshc_model, mshc, .irq = { KW_DT_EMMC_IRQ }, .param = { HZ }, .link = { &card });
    MAP(CLKC, clk_reg, clk);
    MAP(UART0, xuart, uart);
    MAP(I2C0, xi2c, i2c);
    MAP(SPI0, xspi, spi);
    MAP(SPMI0, xspmi, spmi);
    MAP(TIM0, xtimer, timer);
    MAP(WDT0, xwdt, wdt);
    MAP(DMA0, pl080, dma);
    MAP(EMMC, dw_mshc, mshc);
    CHECK(kw_dev_init(0) == 0);
}

void kw_test_area_init(void) { CHECK(kw_dev_init(1) == 0); }

/* The wire from TX to RX: what has left comes back.
 * TX와 RX를 연결해 내보낸 값이 돌아온다. */
static void wire(void *arg)
{
    uint8_t byte;

    (void)arg;
    while (xuart_model_room(&uart) > 0u && xuart_model_take(&uart, &byte, 1) == 1u)
        (void)xuart_model_feed(&uart, &byte, 1);
}

static int look(void)
{
    kw_sim_bus_call(wire, NULL);
    if (wdt.expired == bites)
        return 0;
    bites = wdt.expired;
    xwdt_model_reboot(&wdt);
    return 1;
}

static void first_start(void)
{
    host_info = (struct kw_boot_info){ .version = KW_BOOT_SHARE_VERSION, .rom = KW_BOOT_CHIP_ID << 16 | 1u, .cores = 1,
                                       .reset = KW_BOOT_RESET_POWER };
}

/* Two resets, one by the watchdog and one by software, and every line once in the last start.
 * 워치독과 소프트웨어로 한 번씩 총 두 번 리셋한다. 마지막 기동에 각 줄이 한 번씩 나온다. */
static void test_items(void)
{
    first_start();
    host_run(1, 5, look);
    host_expect("chain.slots:1 crash.retain:1 ");
    CHECK(host.resets == 2u && host.end[0] == '4');
    CHECK(kw_sim_violations == 0u);
}

/* A chip that loses its RAM: the item that has reset it fails, like every other one of the kind, and the run ends.
 * RAM 내용이 사라지는 칩이다. 리셋한 항목과 같은 종류의 다른 항목이 모두 실패하고 실행이 끝난다. */
static void test_ram_lost(void)
{
    first_start();
    host_run(0, 5, look);
    CHECK(host.resets == 1u && host.ended == 1u && host.items == port_num_tests);
    CHECK(host_result("wdt.reset", NULL) == 'f' && host_result("chain.request", NULL) == 'f');
    CHECK(host_result("wdt.feed", NULL) == 'p' && host.end[0] == '0');
}

/* Without the block a reset cannot be told from a first start: nothing resets the chip.
 * 블록이 없으면 리셋과 첫 기동을 구분할 수 없어 칩을 리셋하지 않는다. */
static void test_no_block(void)
{
    first_start();
    host_info.version = 0;
    host_run(1, 5, look);
    host_expect("wdt.reset:2 chain.info:2 chain.request:2 chain.slots:1 crash.retain:1 ");
    CHECK(host.resets == 0u);
}

/* A record that a run left behind which ended with the power does not count.
 * 전원이 꺼져 종료된 실행의 기록은 인정하지 않는다. */
static void test_power_cut(void)
{
    first_start();
    host_run(1, 0, look);                       /* the chip goes off when it asks for its first reset
                                                 * 첫 리셋을 요청할 때 칩의 전원이 꺼진다. */
    CHECK(host.resets == 1u && host.ended == 0u);
    first_start();
    host_run(1, 5, look);
    CHECK(host.resets == 2u && host_result("wdt.reset", NULL) == 'p' && host_result("chain.request", NULL) == 'p');
}

/* What stands behind the drivers breaks: the item of the class says so.
 * 드라이버 뒤의 장치가 고장 나면 해당 클래스의 항목이 보고한다. */
static void test_broken_devices(void)
{
    first_start();
    host_info.version = 0;                      /* no resets in this run / 이번 실행에서는 리셋하지 않는다. */
    eeprom.reg[PORT_FIX_I2C_REG] ^= 1u;
    nor.fail_next = 1;
    host_run(1, 0, look);
    CHECK(host_result("i2c.probe", NULL) == 'p' && host_result("i2c.read", NULL) == 'f');
    CHECK(host_result("flash.rw", NULL) == 'f' && host_result("spi.nor_id", NULL) == 'p');
    CHECK(host.end[0] == '0' && host.ended == 1u);
    eeprom.reg[PORT_FIX_I2C_REG] ^= 1u;
}

KW_TESTS_BEGIN
    KW_TEST(test_items)
    KW_TEST(test_ram_lost)
    KW_TEST(test_no_block)
    KW_TEST(test_power_cut)
    KW_TEST(test_broken_devices)
KW_TESTS_END

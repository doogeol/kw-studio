/* Host test: a serial driver that comes and goes while threads use its port. The "module" is the memory `image`: when the
 * driver is unregistered, every function in it is replaced by one that counts the call.
 * 스레드가 포트를 사용하는 동안 직렬 드라이버가 들어오고 나가는 상황을 호스트에서 테스트한다. 메모리 image가 모듈 역할을 한다.
 * 드라이버 등록을 해제하면 모듈의 모든 함수를 호출 횟수를 세는 함수로 교체한다. */
#include "serial_bench.h"
#include <kw/dtcfg/muart.h>

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }

#define LATE (&kw_dev_late0)

static struct xuart_model m;
static uint32_t late_calls;             /* calls of the driver after it has gone / 드라이버를 제거한 뒤의 호출 횟수 */

/* ---- the driver ------------------------------------------------------------------------------------------
 * 드라이버 */
struct muart_data {
    struct kw_serial_port port;
};
_Static_assert(sizeof(struct muart_data) <= KW_DT_DATA_WORDS_MUART * sizeof(uintptr_t), "muart: raise data-words in muart.json");

static uintptr_t reg(const struct kw_device *dev, uint32_t off) { return ((const struct muart_cfg *)dev->cfg)->res.base + off; }

static uint32_t muart_fifo_fill(const struct kw_device *dev, const uint8_t *buf, uint32_t len)
{
    uint32_t n;

    for (n = 0; n < len && (kw_reg_read32(reg(dev, XUART_STATUS)) & XUART_ST_TXNF) != 0u; n++)
        kw_reg_write32(reg(dev, XUART_DATA), buf[n]);
    return n;
}

static uint32_t muart_fifo_read(const struct kw_device *dev, uint8_t *buf, uint32_t len, uint32_t *status)
{
    uint32_t n;

    *status = 0;
    for (n = 0; n < len && (kw_reg_read32(reg(dev, XUART_STATUS)) & XUART_ST_RXNE) != 0u; n++)
        buf[n] = (uint8_t)kw_reg_read32(reg(dev, XUART_DATA));
    return n;
}

static int muart_configure(const struct kw_device *dev, const struct kw_uart_config *c)
{
    uint32_t ctrl = kw_reg_read32(reg(dev, XUART_CTRL)) & (XUART_CTRL_RXIE | XUART_CTRL_TXIE);

    kw_reg_write32(reg(dev, XUART_CTRL), 0u);
    kw_reg_write32(reg(dev, XUART_BAUDDIV), 8000000u / c->baud);
    kw_reg_write32(reg(dev, XUART_CTRL), ctrl | XUART_CTRL_EN | XUART_CTRL_BITS);
    return KW_OK;
}

static void irq_bit(const struct kw_device *dev, uint32_t bit, int on)
{
    kw_reg_update32(reg(dev, XUART_CTRL), bit, on ? bit : 0u);
}
static void muart_rx_irq(const struct kw_device *dev, int on) { irq_bit(dev, XUART_CTRL_RXIE, on); }
static void muart_tx_irq(const struct kw_device *dev, int on) { irq_bit(dev, XUART_CTRL_TXIE, on); }
static int  muart_tx_idle(const struct kw_device *dev) { return (kw_reg_read32(reg(dev, XUART_STATUS)) & XUART_ST_TXIDLE) != 0u; }

static int muart_isr(const struct kw_device *dev)
{
    uint32_t c = kw_reg_read32(reg(dev, XUART_CTRL)), st = kw_reg_read32(reg(dev, XUART_STATUS));
    int rx = (c & XUART_CTRL_RXIE) != 0u && (st & XUART_ST_RXNE) != 0u;
    int tx = (c & XUART_CTRL_TXIE) != 0u && (st & XUART_ST_TXNF) != 0u;

    if (rx)
        kw_serial_rx_service(dev);
    if (tx)
        kw_serial_tx_service(dev);
    return rx || tx;
}

static int muart_probe(const struct kw_device *dev)
{
    static const struct kw_uart_config c = { .baud = 1000000, .data_bits = 8, .stop_bits = 1 };

    return kw_serial_port_init(dev, &c);
}

static void muart_remove(const struct kw_device *dev)
{
    kw_serial_port_stop(dev);
    kw_reg_write32(reg(dev, XUART_CTRL), 0u);
}

const struct kw_serial_ops muart_api = {
    .fifo_fill = muart_fifo_fill, .fifo_read = muart_fifo_read, .configure = muart_configure,
    .rx_irq = muart_rx_irq, .tx_irq = muart_tx_irq, .tx_idle = muart_tx_idle,
};
static const struct kw_driver muart_drv = { .isr = muart_isr, .probe = muart_probe, .remove = muart_remove };

/* ---- its memory ----------------------------------------------------------------------------------------------
 * 드라이버 메모리 */
static struct { struct kw_driver drv; struct kw_serial_ops api; } image;

static int gone(void) { (void)add(&late_calls, 1); return KW_EIO; }
static int gone_dev(const struct kw_device *dev) { (void)dev; return gone(); }
static void gone_remove(const struct kw_device *dev) { (void)dev; (void)gone(); }
static uint32_t gone_fill(const struct kw_device *dev, const uint8_t *b, uint32_t n) { (void)dev; (void)b; (void)n; (void)gone(); return 0; }
static uint32_t gone_read(const struct kw_device *dev, uint8_t *b, uint32_t n, uint32_t *st)
{
    (void)dev; (void)b; (void)n;
    *st = 0;
    (void)gone();
    return 0;
}
static int gone_configure(const struct kw_device *dev, const struct kw_uart_config *c) { (void)dev; (void)c; return gone(); }
static void gone_irq(const struct kw_device *dev, int on) { (void)dev; (void)on; (void)gone(); }

static int load(void)
{
    image.api = muart_api;
    image.drv = muart_drv;
    image.drv.api = &image.api;
    return kw_serial_driver_register(&image.drv, KW_DT_COMPAT_MUART);
}

static int unload(void)
{
    int r = kw_driver_unregister(&image.drv);

    if (r == KW_OK) {
        image.drv = (struct kw_driver){ gone_dev, gone_dev, gone_remove, gone_dev, gone_dev, &image.api };
        image.api = (struct kw_serial_ops){ gone_fill, gone_read, gone_configure, gone_irq, gone_irq, gone_dev };
    }
    return r;
}

/* ---- tests ------------------------------------------------------------------------------------------------------
 * 테스트 */
void kw_test_boot(void)
{
    static struct kw_sim_region r;

    kw_sim_bus_reset();
    place(&m, &r, &kw_sim_host_env, KW_DT_LATE0_REG_BASE, (struct kw_sim_model_cfg){ .irq = { KW_DT_LATE0_IRQ } }, "late0");
    CHECK(kw_dev_init(0) == 0);
}

static int same(const uint8_t *b, const char *text) { return memcmp(b, text, strlen(text)) == 0; }

static void never(void *arg, uint8_t c, uint32_t status) { (void)c; (void)status; (void)add(arg, 1); }

static void test_no_driver(void)
{
    struct kw_uart_config c;
    uint8_t b;

    CHECK(kw_dev_init(1) == 0 && kw_dev_find("late0") == LATE && !kw_dev_is_ready(LATE));
    CHECK(kw_serial_read(LATE, &b, 1, KW_FOREVER) == KW_ENODEV && kw_serial_write(LATE, "x", 1) == KW_ENODEV);
    CHECK(kw_serial_write_atomic(LATE, "x", 1) == KW_ENODEV && kw_serial_write_polled(LATE, "x", 1) == 0u);
    CHECK(kw_serial_flush(LATE, 1) == KW_ENODEV && kw_serial_get_config(LATE, &c) == KW_ENODEV);
    CHECK(kw_serial_set_rx_callback(LATE, never, &late_calls) == KW_ENODEV && kw_serial_rx_avail(LATE) == 0u);
    CHECK(kw_sim_access_count() == 0u);

    image.api = muart_api;                      /* a table without a mandatory operation / 필수 연산 하나가 빠진 테이블 */
    image.api.configure = NULL;
    image.drv = muart_drv;
    image.drv.api = &image.api;
    CHECK(kw_serial_driver_register(&image.drv, KW_DT_COMPAT_MUART) == KW_EINVAL && kw_sim_access_count() == 0u);
}

static void test_load(void)
{
    uint8_t b[8];
    uint32_t called = 0;

    CHECK(load() == KW_OK && kw_dev_is_ready(LATE));
    CHECK(kw_serial_write(LATE, "loaded", 6) == 6 && take_all(&m, b, 6) == 6u && same(b, "loaded"));
    CHECK(feed(&m, "k", 1) == 1 && kw_serial_read(LATE, b, 1, 1000) == 1 && b[0] == 'k');
    /* What the first driver leaves must not reach the second one: a callback, bytes in the ring, counters.
     * 첫 드라이버가 남긴 콜백, 링 버퍼의 바이트, 카운터가 두 번째 드라이버에 넘어가면 안 된다. */
    CHECK(feed(&m, "old", 3) == 3);
    UNTIL(kw_serial_rx_avail(LATE) == 3u);
    CHECK(kw_serial_set_rx_callback(LATE, never, &called) == KW_OK && unload() == KW_OK);
    CHECK(load() == KW_OK && kw_serial_rx_avail(LATE) == 0u);
    CHECK(feed(&m, "n", 1) == 1 && kw_serial_read(LATE, b, 1, 1000) == 1 && b[0] == 'n' && called == 0u);
    CHECK(kw_dev_get(LATE) == KW_OK && unload() == KW_EBUSY);
    kw_dev_put(LATE);
    CHECK(unload() == KW_OK && late_calls == 0u);
}

static uint32_t stop, nodev, moved, other;

static void user(void *arg)
{
    uint8_t b[100];
    int r;

    memset(b, 'w', sizeof b);
    while (value(&stop) == 0u) {
        r = arg != NULL ? kw_serial_write(LATE, b, sizeof b) : kw_serial_read(LATE, b, sizeof b, KW_FOREVER);
        (void)add(r > 0 ? &moved : r == KW_ENODEV ? &nodev : &other, 1);
        if (r == KW_ENODEV)
            (void)kw_thread_sleep(1);
    }
    (void)kw_sem_give(&done);
}

/* Readers that wait for ever and writers that wait for the ring, while the driver is replaced again and again: everybody
 * comes out of the class each time, and nobody calls a driver that has gone.
 * 무기한 대기하는 읽기 스레드와 링 버퍼를 기다리는 쓰기 스레드가 있는 동안 드라이버를 계속 교체한다. 매번 모든 스레드가
 * 클래스를 빠져나오며 제거된 드라이버를 아무도 호출하지 않는다. */
static void test_replaced_under_load(void)
{
    kw_thread_t *t[5];
    uint32_t i, k;

    for (i = 0; i < 5u; i++)
        t[i] = spawn("user", user, i < 3u ? NULL : &stop, (uint8_t)(11u + i % 2u), KW_AFFINITY_ANY);
    for (i = 0; i < 300u; i++) {
        CHECK(load() == KW_OK);
        if (i % 3u == 0u)
            freeze(&m, 1);                      /* the ring fills and stays full / 링 버퍼가 가득 찬 상태로 유지된다. */
        (void)feed(&m, "r", 1);
        (void)kw_thread_sleep(i % 5u);
        CHECK(unload() == KW_OK);
        freeze(&m, 0);
        (void)kw_thread_sleep(i % 2u);
        while (take(&m, stacks[MAX_THREADS - 1], sizeof stacks[0]) != 0u) { }
    }
    set(&stop, 1);
    CHECK(load() == KW_OK);                     /* a reader may have begun to wait just now: a byte for each
                                                 * 읽기 스레드가 방금 대기를 시작했을 수도 있으므로 각각 한 바이트씩 보낸다. */
    for (k = 0; k < 3u; k++) {
        (void)feed(&m, "e", 1);
        (void)kw_thread_sleep(5);
    }
    CHECK(unload() == KW_OK);
    wait_done(5);
    for (i = 0; i < 5u; i++)
        CHECK(kw_thread_join(t[i], 1000) == KW_OK);
    CHECK(late_calls == 0u && other == 0u && nodev >= 300u && moved >= 100u);
    CHECK(((struct kw_serial_port *)LATE->data)->tx_lock.owner == NULL && kw_sim_dma_live() == 0u);
    CHECK(kw_sim_violations == 0u && kw_irq_spurious == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_no_driver)
    KW_TEST(test_load)
    KW_TEST(test_replaced_under_load)
KW_TESTS_END

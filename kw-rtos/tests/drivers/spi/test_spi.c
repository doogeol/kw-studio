/* Host test of class spi: the class core and the model controller on the kernel stand-in, one host thread.
 * spi 클래스의 호스트 테스트다. 호스트 스레드 하나로 커널 대역에서 클래스 코어와 모델 컨트롤러를 검사한다. */
#include <stdio.h>
#include <string.h>
#include "devicetree_generated.h"
#include <kw/drivers/spi.h>
#include <kw/dtcfg/spiplain.h>
#include <kw/dtcfg/xspi.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "spi/xspi.h"
#include "spi_world.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the device behind the chip select ----------------------------------------------------------------
 * 칩 선택 라인에 연결된 장치 */
/* Answers bit for bit what it got one byte before, inverted; the first byte of a cycle is 5Ah. It records everything.
 * 한 바이트 전에 받은 각 비트를 반전해 그대로 돌려준다. 매 주기의 첫 바이트는 5Ah다. 모든 동작을 기록한다. */
struct echo {
    struct spi_slave pins;
    uint32_t on, off, bits, mode, hz, clocks;
    uint8_t in[256], out;
    uint32_t n;
    uint32_t lines[600];                            /* levels of the lines, one entry per clock
                                                     * 라인 레벨을 클록마다 한 항목씩 기록한다. */
};
static struct echo dev0, dev1;

static void echo_select(struct spi_slave *s, int on, uint32_t mode, uint32_t hz)
{
    struct echo *e = (struct echo *)s;

    if (!on) {
        e->off++;
        return;
    }
    e->on++;
    e->mode = mode;
    e->hz = hz;
    e->bits = e->n = e->clocks = 0;
    e->out = 0x5A;
}
static uint32_t echo_clock(struct spi_slave *s, uint32_t out, uint32_t driven)
{
    struct echo *e = (struct echo *)s;
    uint32_t lv = (out & driven) | (~driven & 15u);

    if (e->clocks < 600u)
        e->lines[e->clocks++] = lv | driven << 4;
    if (driven == 0u)                               /* two or four lines, the device sends: Ah
                                                     * 두 라인 또는 네 라인에서 장치가 Ah를 보낸다. */
        return 0xAu;
    lv = (lv & ~2u) | (uint32_t)(e->out >> (7u - e->bits) & 1u) << 1;
    e->in[e->n & 255u] = (uint8_t)(e->in[e->n & 255u] << 1 | (out & 1u));
    if (++e->bits == 8u) {
        e->out = (uint8_t)~e->in[e->n & 255u];
        e->n++;
        e->bits = 0;
    }
    return lv;
}

/* ---- the world ----------------------------------------------------------------------------------------
 * 테스트 환경 */
static uint32_t writes_ctrl, accesses;
static void watch(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width; (void)value;
    accesses++;
    writes_ctrl += is_write && (addr & 0xFFFu) == XSPI_CTRL;
}

static struct xspi_data *data(const struct kw_device *dev) { return dev->data; }
static int is_free(const struct kw_device *dev) { return data(dev)->bus.lock.nest == 0u; }

#if KW_DT_NUM_UNBOUND > 0
/* spi2 is served by a loadable driver: it comes with every new world and leaves before the next one.
 * spi2는 적재 가능한 드라이버가 담당한다. 테스트 환경을 만들 때마다 드라이버가 들어오고 다음 환경을 만들기 전에 빠진다. */
static int bound;
static void unbind(void)
{
    if (kw_dev_state(&kw_dev_spi2) == KW_DEV_SUSPENDED)     /* a suspended device keeps its driver
                                                             * 일시 중단된 장치는 드라이버를 유지한다. */
        (void)kw_pm_resume();
    if (bound)
        CHECK(kw_driver_unregister(&kw_drv_spiplain) == KW_OK && kw_spi_lock(&kw_dev_spi2) == KW_ENODEV);
    bound = 0;
}
static void bind(void)
{
    CHECK(kw_spi_lock(&kw_dev_spi2) == KW_ENODEV && kw_spi_driver_register(&kw_drv_spiplain, KW_DT_COMPAT_SPIPLAIN) == KW_OK);
    bound = 1;
}
#else
static void unbind(void) { }
static void bind(void) { }
#endif

static void world(void)
{
    unbind();
    kw_sim_bus_reset();
    kw_stub_reset();
    spi_world_map(&kw_sim_host_env);
    memset(&dev0, 0, sizeof dev0);
    memset(&dev1, 0, sizeof dev1);
    dev0.pins = dev1.pins = (struct spi_slave){ echo_select, echo_clock };
    xspi_model_attach(&spi_hw[0], 0, &dev0.pins);
    xspi_model_attach(&spi_hw[0], 1, &dev1.pins);
    xspi_model_attach(&spi_hw[1], 0, &dev0.pins);
    xspi_model_attach(&spi_hw[2], 0, &dev0.pins);
    xspi_model_attach(&spi_hw[3], 0, &dev0.pins);
    memset(kw_dev_spi0.state, 0, sizeof *kw_dev_spi0.state);
    memset(kw_dev_spi1.state, 0, sizeof *kw_dev_spi1.state);
    memset(kw_dev_spi2.state, 0, sizeof *kw_dev_spi2.state);
    memset(kw_dev_spi3.state, 0, sizeof *kw_dev_spi3.state);
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(&kw_dev_spi0));
    bind();
    accesses = writes_ctrl = 0;
    kw_sim_watch(watch, NULL);
}

#define CLEAN() CHECK(kw_sim_violations == 0 && is_free(&kw_dev_spi0) && is_free(&kw_dev_spi1) && is_free(&kw_dev_spi2) && is_free(&kw_dev_spi3))

static const struct kw_spi_config slow = { 1000000u, KW_SPI_MODE_0, 8u, 0u, 0u };

/* ---- transfers ----------------------------------------------------------------------------------------
 * 전송 */
static void test_transfer(void)
{
    static uint8_t raw[12];
    uint8_t *rx = raw + 1;                          /* an odd address / 홀수 주소 */
    const uint8_t tx[3] = { 0x11, 0x22, 0x33 };
    const struct kw_spi_buf bufs[2] = { { tx, rx, 3u }, { NULL, rx + 3, 5u } };

    world();
    CHECK(kw_spi_transfer(&kw_dev_spi0, &slow, bufs, 2u) == KW_OK);
    CHECK(dev0.on == 1u && dev0.off == 1u && dev0.n == 8u && dev0.hz == 1000000u && dev0.mode == 0u && dev1.on == 0u);
    CHECK(memcmp(dev0.in, "\x11\x22\x33\xFF\xFF\xFF\xFF\xFF", 8) == 0);
    CHECK(rx[0] == 0x5A && rx[1] == 0xEE && rx[2] == 0xDD && rx[3] == 0xCC && rx[4] == 0x00 && rx[7] == 0x00);
    CHECK(kw_spi_write_then_read(&kw_dev_spi0, &slow, tx, 3u, rx, 2u) == KW_OK && dev0.n == 5u && rx[0] == 0xCC);
    CHECK(kw_spi_write_then_read(&kw_dev_spi0, &slow, tx, 1u, NULL, 0u) == KW_OK && dev0.n == 1u);
    CLEAN();
}

/* A configuration is compared by its contents, wherever the object lies, and programmed with the chip select released.
 * 설정은 객체의 위치와 무관하게 내용으로 비교하고 칩 선택을 해제한 상태에서 기록한다. */
static void one(const struct kw_device *bus, uint32_t hz, uint8_t mode, uint8_t cs, int want)
{
    struct kw_spi_config cfg = { hz, mode, 8u, cs, 0u };            /* a fresh copy on the stack / 스택에 새로 만든 복사본 */
    uint8_t b = 0x3C;
    const struct kw_spi_buf buf = { &b, NULL, 1u };

    CHECK(kw_spi_transfer(bus, &cfg, &buf, 1u) == want);
}
static void test_config(void)
{
    struct kw_spi_config cfg = slow;
    uint8_t b = 0;
    const struct kw_spi_buf buf = { &b, NULL, 1u };
    uint32_t i;

    world();
    one(&kw_dev_spi0, 1000000u, KW_SPI_MODE_0, 0u, KW_OK);
    CHECK(spi_hw[0].setups == 1u && writes_ctrl == 3u);             /* set up, select, release / 설정, 선택, 해제 순서 */
    one(&kw_dev_spi0, 1000000u, KW_SPI_MODE_0, 0u, KW_OK);
    CHECK(spi_hw[0].setups == 1u && writes_ctrl == 5u);
    for (i = 0; i < 4u; i++) {
        one(&kw_dev_spi0, 4000000u, KW_SPI_MODE_3, 1u, KW_OK);
        CHECK(spi_hw[0].setups == 2u + 2u * i && dev1.mode == 3u && dev1.hz <= 4000000u && dev1.hz > 3800000u);
        one(&kw_dev_spi0, 1000000u, KW_SPI_MODE_0, 0u, KW_OK);
        CHECK(spi_hw[0].setups == 3u + 2u * i && dev0.mode == 0u && dev0.hz == 1000000u);
    }
    i = spi_hw[0].setups;
    CHECK(kw_spi_transfer(&kw_dev_spi0, &cfg, &buf, 1u) == KW_OK && spi_hw[0].setups == i);
    cfg.hz = 2000000u;                                              /* the same object, changed in place
         * 같은 객체를 제자리에서 변경 */
    CHECK(kw_spi_transfer(&kw_dev_spi0, &cfg, &buf, 1u) == KW_OK && spi_hw[0].setups == i + 1u && dev0.hz == 2000000u);
    cfg.mode = KW_SPI_LSB_FIRST | KW_SPI_CS_HIGH;
    b = 0x01;
    CHECK(kw_spi_transfer(&kw_dev_spi0, &cfg, &buf, 1u) == KW_OK && dev0.in[0] == 0x80 && dev0.mode == 0x0Cu);
    CLEAN();
}

static void test_limits(void)
{
    struct kw_spi_config cfg = slow;
    uint8_t b = 0;
    struct kw_spi_buf buf[2] = { { &b, NULL, 1u }, { &b, NULL, 0u } };
    uint32_t before;

    world();
    one(&kw_dev_spi0, 60000000u, KW_SPI_MODE_0, 0u, KW_OK);         /* above half of the input clock
         * 입력 클록의 절반을 넘는다. */
    CHECK(dev0.hz == 50000000u);
    one(&kw_dev_spi0, 0x80000000u, KW_SPI_MODE_0, 0u, KW_OK);
    CHECK(dev0.hz == 50000000u);
    one(&kw_dev_spi0, 0xFFFFFFFFu, KW_SPI_MODE_0, 0u, KW_OK);
    CHECK(dev0.hz == 50000000u);
    one(&kw_dev_spi0, 33333333u, KW_SPI_MODE_0, 0u, KW_OK);         /* never above what was asked for
         * 요청한 값을 절대 넘지 않는다. */
    CHECK(dev0.hz == 25000000u);
    before = accesses;
    one(&kw_dev_spi0, 700u, KW_SPI_MODE_0, 0u, KW_EINVAL);          /* 100 MHz / 2 / 65536 = 762 Hz
         * 주파수는 100 MHz / 2 / 65536 = 762 Hz다. */
    CHECK(accesses == before && data(&kw_dev_spi0)->bus.cur.hz == 0u);
    one(&kw_dev_spi0, 763u, KW_SPI_MODE_0, 0u, KW_OK);
    before = accesses;
    one(&kw_dev_spi0, 0u, KW_SPI_MODE_0, 0u, KW_EINVAL);
    one(&kw_dev_spi0, 1000000u, KW_SPI_MODE_0, 5u, KW_ENOTSUP);     /* chip select 5 of 2
         * 칩 선택 라인이 2개인데 5번을 지정한다. */
    one(&kw_dev_spi0, 1000000u, 0x80u, 0u, KW_ENOTSUP);
    cfg.bits = 16u;
    CHECK(kw_spi_transfer(&kw_dev_spi0, &cfg, buf, 1u) == KW_ENOTSUP);
    CHECK(kw_spi_transfer(&kw_dev_spi0, NULL, buf, 1u) == KW_EINVAL && kw_spi_transfer(&kw_dev_spi0, &slow, NULL, 1u) == KW_EINVAL);
    CHECK(kw_spi_transfer(&kw_dev_spi0, &slow, buf, 0u) == KW_EINVAL && kw_spi_transfer(&kw_dev_spi0, &slow, buf, 2u) == KW_EINVAL);
    CHECK(accesses == before);
    CLEAN();
}

/* The time limit follows the rate: a slow bus is not a dead one.
 * 제한 시간은 전송 속도에 맞춘다. 버스가 느리다고 해서 멈춘 것은 아니다. */
static void test_time(void)
{
    uint8_t rx = 0;
    const struct kw_spi_buf buf = { NULL, &rx, 1u };
    struct kw_spi_config cfg = slow;
    uint64_t t0;

    world();
    cfg.hz = 4000u;
    t0 = kw_sim_time_us();
    CHECK(kw_spi_transfer(&kw_dev_spi0, &cfg, &buf, 1u) == KW_OK && rx == 0x5A && kw_sim_time_us() - t0 >= 2000u);
    spi_hw[0].stuck = 1;
    t0 = kw_sim_time_us();
    CHECK(kw_spi_transfer(&kw_dev_spi0, &slow, &buf, 1u) == KW_ETIMEOUT);
    CHECK(kw_sim_time_us() - t0 >= 108u && kw_sim_time_us() - t0 <= 130u && dev0.off == dev0.on);
    spi_hw[0].stuck = 0;
    CHECK(kw_spi_transfer(&kw_dev_spi0, &slow, &buf, 1u) == KW_OK);
    CLEAN();
}

/* ---- the lock ------------------------------------------------------------------------------------------
 * 잠금 */
static void test_held(void)
{
    uint8_t b = 7;
    const struct kw_spi_buf buf = { &b, NULL, 1u };
    const struct kw_spi_mem_op op = { .opcode = 0x9F, .data = &b, .len = 1u };
    uint32_t key;

    world();
    CHECK(kw_spi_transfer_held(&kw_dev_spi0, &slow, &buf, 1u) == KW_EPERM && kw_spi_mem_held(&kw_dev_spi0, &slow, &op) == KW_EPERM);
    CHECK(accesses == 0u);
    CHECK(kw_spi_lock(&kw_dev_spi0) == KW_OK && kw_spi_lock(&kw_dev_spi0) == KW_OK);
    CHECK(kw_spi_transfer_held(&kw_dev_spi0, &slow, &buf, 1u) == KW_OK && kw_spi_transfer(&kw_dev_spi0, &slow, &buf, 1u) == KW_OK);
    CHECK(kw_spi_mem_held(&kw_dev_spi0, &slow, &op) == KW_OK && kw_spi_transfer_held(&kw_dev_spi0, &slow, &buf, 0u) == KW_EINVAL);
    kw_spi_unlock(&kw_dev_spi0);
    CHECK(kw_spi_transfer_held(&kw_dev_spi0, &slow, &buf, 1u) == KW_OK);
    kw_spi_unlock(&kw_dev_spi0);
    CHECK(kw_spi_transfer_held(&kw_dev_spi0, &slow, &buf, 1u) == KW_EPERM);

    CHECK(kw_pm_suspend() == KW_OK);
    accesses = 0;
    CHECK(kw_spi_lock(&kw_dev_spi0) == KW_ENODEV && kw_spi_transfer(&kw_dev_spi0, &slow, &buf, 1u) == KW_ENODEV);
    CHECK(kw_spi_mem(&kw_dev_spi0, &slow, &op) == KW_ENODEV && kw_spi_transfer_held(&kw_dev_spi0, &slow, &buf, 1u) == KW_EPERM);
    CHECK(accesses == 0u);
    CHECK(kw_pm_resume() == 0);
    CHECK(kw_spi_transfer(&kw_dev_spi0, &slow, &buf, 1u) == KW_OK && dev0.hz == 1000000u);      /* programmed again
         * 다시 설정한다. */
    CLEAN();
    key = kw_irq_lock();
    CHECK(kw_spi_transfer(&kw_dev_spi0, &slow, &buf, 1u) == KW_OK);     /* free: granted, and nothing in it blocks
         * 비어 있어 바로 획득하며 내부에서도 대기하지 않는다. */
    kw_irq_unlock(key);
    CHECK(is_free(&kw_dev_spi0));
}

/* ---- memory commands ----------------------------------------------------------------------------------
 * 메모리 명령 */
#define MEM(op_, al, a, d, f, p, l) \
    (struct kw_spi_mem_op){ .opcode = (op_), .addr_len = (al), .dummy = (d), .flags = (f), .addr = (a), .data = (p), .len = (l) }

static void test_mem_fallback(void)
{
    uint8_t rx[4] = { 0 }, tx[2] = { 0xC3, 0x99 };
    struct kw_spi_mem_op op;
    uint32_t n;

    world();
    op = MEM(0x03, 3, 0x123456u, 0, 0, rx, 4u);
    CHECK(kw_spi_mem(&kw_dev_spi2, &slow, &op) == KW_OK && dev0.on == 1u && dev0.n == 8u && memcmp(dev0.in, "\x03\x12\x34\x56\xFF\xFF\xFF\xFF", 8) == 0);
    CHECK(rx[0] == 0xA9 && rx[1] == 0x00);
    op = MEM(0x0B, 3, 0xABCDEFu, 8, 0, rx, 1u);
    CHECK(kw_spi_mem(&kw_dev_spi2, &slow, &op) == KW_OK && dev0.n == 6u && memcmp(dev0.in, "\x0B\xAB\xCD\xEF\xFF\xFF", 6) == 0);
    op = MEM(0xE1, 4, 0x01234567u, 0, KW_SPI_MEM_OUT, tx, 2u);
    CHECK(kw_spi_mem(&kw_dev_spi2, &slow, &op) == KW_OK && dev0.n == 7u && memcmp(dev0.in, "\xE1\x01\x23\x45\x67\xC3\x99", 7) == 0);
    op = MEM(0x06, 0, 0, 0, 0, NULL, 0u);
    CHECK(kw_spi_mem(&kw_dev_spi2, &slow, &op) == KW_OK && dev0.n == 1u && dev0.in[0] == 0x06);
    op = MEM(0x5A, 3, 0, 32, 0, rx, 1u);                            /* the longest header / 가장 긴 헤더 */
    CHECK(kw_spi_mem(&kw_dev_spi2, &slow, &op) == KW_OK && dev0.n == 9u);

    accesses = 0;
    n = dev0.on;
    op = MEM(0x6B, 3, 0, 8, KW_SPI_MEM_DATA_4, rx, 1u);
    CHECK(kw_spi_mem(&kw_dev_spi2, &slow, &op) == KW_ENOTSUP);
    op = MEM(0x0B, 3, 0, 6, 0, rx, 1u);
    CHECK(kw_spi_mem(&kw_dev_spi2, &slow, &op) == KW_ENOTSUP);
    op = MEM(0x0B, 3, 0, 40, 0, rx, 1u);
    CHECK(kw_spi_mem(&kw_dev_spi2, &slow, &op) == KW_ENOTSUP);
    op = MEM(0x0B, 3, 0, 8, KW_SPI_MEM_CHECK, NULL, 1u);
    CHECK(kw_spi_mem(&kw_dev_spi2, &slow, &op) == KW_OK);
    op = MEM(0xEB, 3, 0, 6, KW_SPI_MEM_CHECK | KW_SPI_MEM_ADDR_4 | KW_SPI_MEM_DATA_4, NULL, 1u);
    CHECK(kw_spi_mem(&kw_dev_spi2, &slow, &op) == KW_ENOTSUP);
    op = MEM(0x20, 3, 0x1000000u, 0, 0, NULL, 0u);                  /* on three bytes this would be sector 0
         * 3바이트로는 섹터 0이 된다. */
    CHECK(kw_spi_mem(&kw_dev_spi2, &slow, &op) == KW_EINVAL);
    CHECK(accesses == 0u && dev0.on == n);
    CLEAN();
}

static void test_mem(void)
{
    uint8_t rx[4] = { 0 }, tx[2] = { 0xC3, 0x99 };
    struct kw_spi_config cfg = slow;
    struct kw_spi_mem_op op;
    const struct kw_spi_buf buf = { tx, NULL, 1u };
    uint32_t i, ok = 0;

    world();
    /* EBh: 8 clocks opcode, 6 clocks address, 6 dummy clocks with all lines high, 2 clocks per byte.
     * EBh는 명령 코드에 8클록, 주소에 6클록, 모든 라인을 High로 둔 더미 구간에 6클록, 데이터 바이트마다 2클록을 쓴다. */
    op = MEM(0xEB, 3, 0x123456u, 6, KW_SPI_MEM_ADDR_4 | KW_SPI_MEM_DATA_4, rx, 2u);
    CHECK(kw_spi_mem(&kw_dev_spi3, &slow, &op) == KW_OK && dev0.on == 1u && dev0.off == 1u && dev0.clocks == 8u + 6u + 6u + 4u);
    for (i = 0; i < 6u; i++)
        ok += dev0.lines[8u + i] == (0xF0u | (0x123456u >> (20u - 4u * i) & 15u));
    for (i = 14; i < 20u; i++)
        ok += dev0.lines[i] == 0xFFu;
    for (; i < 24u; i++)
        ok += dev0.lines[i] >> 4 == 0u;                             /* the controller drives nothing
             * 컨트롤러가 어떤 라인도 구동하지 않는다. */
    CHECK(ok == 16u && rx[0] == 0xAA && rx[1] == 0xAA);
    op = MEM(0x32, 3, 0, 0, KW_SPI_MEM_DATA_4 | KW_SPI_MEM_OUT, tx, 2u);
    CHECK(kw_spi_mem(&kw_dev_spi0, &slow, &op) == KW_OK && dev0.clocks == 8u + 24u + 4u && dev0.lines[32] == 0xFCu && dev0.lines[35] == 0xF9u);
    op = MEM(0x3B, 3, 0, 8, KW_SPI_MEM_DATA_2, rx, 1u);
    CHECK(kw_spi_mem(&kw_dev_spi0, &slow, &op) == KW_OK && dev0.clocks == 8u + 24u + 8u + 4u && rx[0] == 0xAA);
    op = MEM(0x03, 3, 0x123456u, 0, 0, rx, 1u);                     /* back on one line / 다시 한 라인으로 전환한다. */
    CHECK(kw_spi_mem(&kw_dev_spi0, &slow, &op) == KW_OK && memcmp(dev0.in, "\x03\x12\x34\x56", 4) == 0);

    /* What this controller cannot do, and nothing but the question.
     * 이 컨트롤러가 할 수 없는 작업의 지원 여부만 묻는다. */
    accesses = 0;
    op = MEM(0x6B, 3, 0, 8, KW_SPI_MEM_DATA_4, rx, 1u);
    CHECK(kw_spi_mem(&kw_dev_spi1, &slow, &op) == KW_ENOTSUP);      /* one line / 라인 하나 */
    op.flags |= KW_SPI_MEM_CHECK;
    CHECK(kw_spi_mem(&kw_dev_spi1, &slow, &op) == KW_ENOTSUP && kw_spi_mem(&kw_dev_spi0, &slow, &op) == KW_OK);
    op.data = NULL;
    CHECK(kw_spi_mem(&kw_dev_spi0, &slow, &op) == KW_OK);
    op.flags &= (uint8_t)~KW_SPI_MEM_CHECK;
    CHECK(kw_spi_mem(&kw_dev_spi0, &slow, &op) == KW_EINVAL);
    op = MEM(0xEB, 3, 0, 5, KW_SPI_MEM_ADDR_4 | KW_SPI_MEM_DATA_4, rx, 1u);
    CHECK(kw_spi_mem(&kw_dev_spi0, &slow, &op) == KW_ENOTSUP);      /* half a byte of dummy clocks / 반 바이트 분량의 더미 클록 */
    op = MEM(0x03, 3, 0, 0, KW_SPI_MEM_DATA_4 | KW_SPI_MEM_DATA_2, rx, 1u);
    CHECK(kw_spi_mem(&kw_dev_spi0, &slow, &op) == KW_ENOTSUP);
    op = MEM(0x20, 3, 0x1000000u, 0, 0, NULL, 0u);                  /* more address than the command has bytes for
         * 명령의 주소 바이트 수로 표현할 수 없는 주소 */
    CHECK(kw_spi_mem(&kw_dev_spi0, &slow, &op) == KW_EINVAL && kw_spi_mem(&kw_dev_spi3, &slow, &op) == KW_EINVAL);
    op.addr = 0xFFFFFFFFu;
    op.flags = KW_SPI_MEM_CHECK;
    CHECK(kw_spi_mem(&kw_dev_spi0, &slow, &op) == KW_EINVAL);
    op = MEM(0x03, 5, 0, 0, 0, rx, 1u);
    CHECK(kw_spi_mem(&kw_dev_spi0, &slow, &op) == KW_EINVAL);
    op = MEM(0x03, 3, 0, 0, 0, rx, 1u);
    CHECK(kw_spi_mem(&kw_dev_spi0, NULL, &op) == KW_EINVAL && kw_spi_mem(&kw_dev_spi0, &slow, NULL) == KW_EINVAL);
    cfg.hz = 0u;
    CHECK(kw_spi_mem(&kw_dev_spi0, &cfg, &op) == KW_EINVAL);
    cfg = slow;
    cfg.cs = 7u;
    CHECK(kw_spi_mem(&kw_dev_spi0, &cfg, &op) == KW_ENOTSUP);
    CHECK(accesses == 0u);
    CHECK(kw_spi_transfer(&kw_dev_spi3, &slow, &buf, 1u) == KW_ENOTSUP && accesses == 0u);
    CLEAN();
}

/* ---- faults -------------------------------------------------------------------------------------------
 * 결함 */
static void kill(void *arg) { xspi_model_kill(arg); }
static void freeze(void *arg) { xspi_model_freeze(arg); }

/* The controller dies or sticks after its n-th register access, for every n: a result, never a hang, and the bus is free.
 * 모든 n에 대해 컨트롤러가 n번째 레지스터 접근 뒤에 꺼지거나 멈춘다. 호출은 무한 대기 없이 결과를 반환하고 버스가 풀린다. */
static void test_fault_sweep(void)
{
    uint8_t rx[3];
    const struct kw_spi_buf buf = { NULL, rx, 3u };
    const struct kw_spi_mem_op op = MEM(0xEB, 3, 0x1000u, 6, KW_SPI_MEM_ADDR_4 | KW_SPI_MEM_DATA_4, rx, 3u);
    uint32_t n, how, r_ok = 0, r_time = 0;
    int r;

    for (how = 0; how < 4u; how++) {
        for (n = 1; n < 60u; n++) {
            world();
            kw_sim_at_access(n, (how & 1u) ? freeze : kill, &spi_hw[0]);
            r = (how & 2u) ? kw_spi_mem(&kw_dev_spi0, &slow, &op) : kw_spi_transfer(&kw_dev_spi0, &slow, &buf, 1u);
            CHECK(r == KW_OK || r == KW_ETIMEOUT);
            r_ok += r == KW_OK;
            r_time += r == KW_ETIMEOUT;
            CHECK(is_free(&kw_dev_spi0) && kw_pm_suspend() == KW_OK);
        }
    }
    CHECK(r_ok > 0u && r_time > 0u);
}

/* The class is used through one table per device; a driver that lacks the rule 6 test would be found by the first two.
 * 클래스는 장치마다 테이블 하나를 통해 사용한다. 규칙 6 검사가 빠진 드라이버는 첫 두 검사에서 드러난다. */
static void test_life(void)
{
    uint8_t b = 0;
    const struct kw_spi_buf buf = { &b, NULL, 1u };

    unbind();
    kw_sim_bus_reset();
    kw_stub_reset();
    spi_world_map(&kw_sim_host_env);
    kw_dev_spi0.state->state = KW_DEV_UNBOUND;                  /* never probed: nobody has created its lock
                                                                 * probe한 적이 없어 잠금이 생성되지 않았다. */
    data(&kw_dev_spi0)->bus.lock.owner = (kw_thread_t *)&dev0;
    CHECK(kw_spi_transfer(&kw_dev_spi0, &slow, &buf, 1u) == KW_ENODEV && kw_spi_lock(&kw_dev_spi0) == KW_ENODEV);
    CHECK(kw_sim_access_count() == 0u && data(&kw_dev_spi0)->bus.lock.owner == (kw_thread_t *)&dev0);
    data(&kw_dev_spi0)->bus.lock.owner = NULL;
    CHECK(kw_dev_init(0) == 0 && kw_dev_init(1) == 0);          /* everything at boot: polled
                                                                 * 부팅 중의 모든 처리는 폴링 방식이다. */
    CHECK(kw_spi_transfer(&kw_dev_spi0, &slow, &buf, 1u) == KW_OK);
    CHECK(kw_drv_xspi.suspend(&kw_dev_spi0) == KW_OK && kw_sim_violations == 0);
    kw_drv_xspi.remove(&kw_dev_spi0);                           /* off already: touches nothing
                                                                 * 이미 꺼져 있어 아무것도 건드리지 않는다. */
    CHECK(kw_sim_violations == 0 && is_free(&kw_dev_spi0));
    CHECK(sizeof(struct kw_spi_config) == 8u && sizeof(struct kw_spi_mem_op) <= 24u);
}

int main(void)
{
    test_transfer();
    test_config();
    test_limits();
    test_time();
    test_held();
    test_mem_fallback();
    test_mem();
    test_fault_sweep();
    test_life();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

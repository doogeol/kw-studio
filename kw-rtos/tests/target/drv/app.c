/* The drivers of the model controllers and of the PL080 as machine code on the real kernel, two threads at a time: tests/emu/
 * kernel/run_drv.py attaches the C models of devices.dtsi, talks to the UART from outside and compares what the flash chips,
 * the clock gates and the watchdog hold at the end.
 *
 * The buffers of the flash tests start at odd addresses: a Cortex-M0 has no unaligned word access.
 * 실제 커널에서 모델 컨트롤러와 PL080 드라이버의 기계어를 두 스레드로 동시에 실행한다. tests/emu/kernel/run_drv.py가
 * devices.dtsi의 C 모델을 연결하고 외부에서 UART와 통신한 뒤 플래시 칩, 클록 게이트, 워치독의 최종 상태를 비교한다.
 * Cortex-M0은 정렬되지 않은 워드 접근을 지원하지 않으므로 플래시 테스트 버퍼를 홀수 주소에서 시작한다. */
#include "../kernel/test_image.h"
#include "devicetree_generated.h"
#include <kw/dma_map.h>
#include <kw/drivers/clock.h>
#include <kw/drivers/dma.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/serial.h>
#include <kw/drivers/spi.h>
#include <kw/drivers/timer.h>
#include <kw/drivers/watchdog.h>
#include <kw/guard.h>
#include <kw/storage.h>

FATAL_ENDS_THE_RUN

#define MUST(c) do { if (!(c)) finish(0x100u + __LINE__); } while (0)

/* For the runner: what the program is doing. It waits in ECHO until the lines of the runner have come, and in ASLEEP until the
 * runner has looked at the gates and written AWAKE.
 * 실행기에 프로그램의 진행 상황을 알린다. 실행기의 줄이 도착할 때까지 ECHO에서 기다리고 실행기가 게이트를 확인해 AWAKE를 쓸
 * 때까지 ASLEEP에서 기다린다. */
enum { START, CLOCK, LINES, ECHO, BUS, FLASH, TIME, COPY, ASLEEP, AWAKE };
KW_USED volatile uint32_t stage;
/* For the runner, too: bytes of stack below kw_dev_init(1); below all calls of the classes before those of class flash, and below
 * these as well.
 * 실행기에서 확인하는 스택 바이트 수다. kw_dev_init(1) 아래, flash 클래스 호출 전까지 모든 클래스 호출 아래, flash 클래스
 * 호출까지 포함한 아래쪽을 측정한다. */
KW_USED volatile uint32_t used_start, used_before, used_flash;
KW_USED volatile uint32_t passes;                       /* of the other thread over its part of the chips
                                                         * 다른 스레드가 칩에서 자기 부분을 처리할 때의 값 */

#define ECHO_BYTES  240u                                /* that the runner sends / 실행기가 보내는 것 */
#define LINES_EACH  12u
#define SECTOR      4096u
#define PLACE       0x30F5u                             /* where stage FLASH writes: over the border of a page
                                                         * FLASH 단계가 페이지 경계를 넘어 쓰는 위치 */
#define OTHERS      0x8000u                             /* the part of the other thread / 다른 스레드의 영역 */
#define LENGTH      300u

static kw_thread_t main_t, other_t;
static uint32_t main_stack[1024 / 4] TEST_STACK, other_stack[768 / 4] TEST_STACK;
static uint8_t out[LENGTH + 4u], in[LENGTH + 4u], others[64];
static uint32_t from[16], to[16];
static kw_sem_t go, done, alarm;
static volatile uint32_t flash_ended, periods;

static const struct kw_device *const nor[] = { &kw_dev_nor0, &kw_dev_nor1 };

static uint8_t pattern(uint32_t i, uint32_t seed) { return (uint8_t)(i * 7u + (i >> 8) * 13u + seed); }

static void fill(uint8_t *p, uint32_t n, uint32_t seed)
{
    uint32_t i;

    for (i = 0; i < n; i++)
        p[i] = pattern(i, seed);
}

static int same(const uint8_t *p, uint32_t n, uint32_t seed)
{
    uint32_t i;

    for (i = 0; i < n; i++)
        if (p[i] != pattern(i, seed))
            return 0;
    return 1;
}

/* Bytes of the stack of thread t, the caller, that were used so far below its frame.
 * 호출 스레드 t에서 현재까지 해당 프레임 아래에 사용한 스택 바이트 수. */
static __attribute__((noinline)) uint32_t used(kw_thread_t *t, const uint32_t *stack, uint32_t size)
{
    uintptr_t here = (uintptr_t)__builtin_frame_address(0);

    return size - kw_thread_stack_unused(t) - (uint32_t)((uintptr_t)stack + size - here);
}
#define USED(t, stack) used(&(t), stack, sizeof stack)

/* ---- one device after another ----------------------------------------------------------------------
 * 장치를 하나씩 처리한다 */
static void clocks(void)
{
    const struct kw_device *c = &kw_dev_clkc;

    MUST(kw_clkdev_get_rate(c, 0) == 104000000u && kw_clkdev_get_rate(c, 7) == 104000000u);
    MUST(kw_clkdev_set_rate(c, 7, 1000000u) == KW_OK && kw_clkdev_get_rate(c, 7) == 1000000u);
    MUST(kw_clkdev_set_rate(c, 7, 3000000u) == KW_OK && kw_clkdev_get_rate(c, 7) == 104000000u / 35u);
    MUST(kw_clkdev_set_rate(c, 7, 1000u) == KW_EINVAL && kw_clkdev_set_rate(c, 1, 1000000u) == KW_ENOTSUP);
    MUST(kw_clkdev_enable(c, 7) == KW_OK && kw_clkdev_enable(c, 7) == KW_OK && kw_clkdev_disable(c, 7) == KW_OK);
    MUST(kw_clkdev_enable(c, 8) == KW_EINVAL && kw_clkdev_disable(c, 8) == KW_EINVAL);
    /* One enable of clock 7 is left for the runner.
     * 실행기를 위해 클록 7의 활성화 참조 하나를 남긴다. */
}

/* Lines that must stay whole, from two threads on one port.
 * 두 스레드가 같은 포트로 보내도 온전하게 유지돼야 하는 줄들. */
static void lines(char who)
{
    char line[] = "x 00 abcdefghijklmn\n";
    uint32_t i;

    line[0] = who;
    for (i = 0; i < LINES_EACH; i++) {
        line[2] = (char)('0' + i / 10u);
        line[3] = (char)('0' + i % 10u);
        MUST(kw_serial_write_atomic(&kw_dev_uart0, line, sizeof(line) - 1u) == (int)sizeof(line) - 1);
    }
}

/* Sends back what comes in, with every bit turned over.
 * 수신한 내용의 모든 비트를 뒤집어 돌려보낸다. */
static void echo(void)
{
    uint8_t part[24];
    uint32_t n = 0, i;
    int r;

    while (n < ECHO_BYTES) {
        r = kw_serial_read(&kw_dev_uart0, part, sizeof part, KW_FOREVER);
        MUST(r > 0);
        for (i = 0; i < (uint32_t)r; i++)
            part[i] = (uint8_t)~part[i];
        MUST(kw_serial_write(&kw_dev_uart0, part, (uint32_t)r) == r);
        n += (uint32_t)r;
    }
}

/* The chip select of a flash is closed for everybody but its driver, as 32-bit code, too: the entry says so to a caller, and who
 * jumps past it into the controller trips the guard.
 * 32비트 코드에서도 플래시의 칩 선택 신호는 해당 드라이버만 사용할 수 있다. 진입점에서 호출자에게 이를 알리고 진입점을
 * 건너뛰어 컨트롤러로 들어가면 보호 검사에 걸린다. */
static void closed(void)
{
    static const struct kw_spi_config cfg = { .hz = 20000000u, .bits = 8 };
    static const uint8_t erase[4] = { 0x20 };
    static const struct kw_spi_buf buf = { .tx = erase, .len = 4 };
    static const struct kw_spi_mem_op op = { .opcode = 0x20, .addr_len = 3 };
    static const struct kw_spi_config spare = { .hz = 20000000u, .bits = 8, .cs = 1 };
    const struct kw_device *const buses[] = { &kw_dev_spi0, &kw_dev_qspi0 };
    struct kw_guard_trip t;
    uint32_t i;

    for (i = 0; i < 2u; i++) {
        const struct kw_spi_ops *ops = KW_API(buses[i], struct kw_spi_ops);

        MUST(kw_spi_transfer(buses[i], &cfg, &buf, 1) == KW_EPERM && kw_spi_mem(buses[i], &cfg, &op) == KW_EPERM);
        MUST(kw_spi_lock(buses[i]) == KW_OK);
        MUST(kw_spi_transfer_held(buses[i], &cfg, &buf, 1) == KW_EPERM && kw_spi_mem_held(buses[i], &cfg, &op) == KW_EPERM);
        kw_guard_get(&t);
        MUST(t.trips == 0u);
        kw_spi_unlock(buses[i]);                            /* without the lock no line at all, the free one of spi0 either
                                                             * 잠금 없이는 spi0의 빈 라인까지 어느 라인도 쓸 수 없다 */
        if (i == 0u)
            MUST(ops->mem(buses[i], &spare, &op) == KW_EPERM && ops->transfer(buses[i], &spare, &buf, 1) == KW_EPERM);
        kw_guard_get(&t);
        MUST(t.trips == 0u && kw_spi_lock(buses[i]) == KW_OK);
        MUST(ops->mem(buses[i], &cfg, &op) == KW_EGUARD && (i != 0u || ops->transfer(buses[i], &cfg, &buf, 1) == KW_EGUARD));
        MUST(buses[i]->drv->resume(buses[i]) == KW_EGUARD && buses[i]->drv->probe(buses[i]) == KW_EGUARD);   /* not the driver core
             * 드라이버 코어가 아니다 */
        kw_spi_unlock(buses[i]);
        kw_guard_get(&t);
        MUST(t.trips == 4u - i && t.site == KW_GUARD_SITE_SPI_CS && t.start == (uint32_t)(uintptr_t)buses[i] && t.count == 0u && t.latched == 1u);
        MUST(kw_flash_write(nor[i], 0, erase, 1) == KW_EGUARD);
        kw_guard_record = (struct kw_guard_trip){ 0 };              /* as after a reset: the rest of the test writes
             * 리셋 직후 상태로 둔다. 이후 테스트에서 쓴다 */
    }
}

/* The same for DMA: the registers of a controller with a flash, and those of the DMA controller itself, are the end of no transfer, and
 * nobody but the class core starts one, whatever its addresses are. Nor does anybody but the driver core start a device anew.
 * DMA도 같다. 플래시가 연결된 컨트롤러와 DMA 컨트롤러 자체의 레지스터는 어떤 전송의 시작점이나 끝점도 될 수 없다. 주소와
 * 관계없이 클래스 코어만 전송을 시작한다. 장치를 다시 시작할 수 있는 쪽도 드라이버 코어뿐이다. */
static void closed_to_dma(void)
{
    static const uint32_t regs[] = { KW_DT_SPI0_REG_BASE, KW_DT_SPI0_REG_BASE + 8u, KW_DT_QSPI0_REG_BASE + 0x10u, KW_DT_DMA0_REG_BASE + 0x100u };
    const struct kw_device *const dma = &kw_dev_dma0;
    const struct kw_dma_ops *ops = KW_API(dma, struct kw_dma_ops);
    struct kw_dma_xfer x = { .len = sizeof to, .width = 4u }, y;
    struct kw_guard_trip t;
    uint32_t i;

    MUST(kw_dma_request(dma, 6u, 0u, NULL, NULL) == KW_OK);
    MUST(kw_dma_map(from, sizeof from, KW_DMA_TO_DEVICE, &x.src) == KW_OK && kw_dma_map(to, sizeof to, KW_DMA_FROM_DEVICE, &x.dst) == KW_OK);
    to[0] = 0x5A5A5A5Au;
    MUST(ops->start(dma, 6u, &x, 2u) == KW_EGUARD);
    kw_guard_get(&t);
    MUST(t.trips == 1u && t.site == KW_GUARD_SITE_DMA_PASS && t.start == (uint32_t)(uintptr_t)dma && t.count == 6u);
    kw_guard_record = (struct kw_guard_trip){ 0 };          /* as after a reset / 리셋 직후처럼 */
    for (i = 0; i < sizeof regs / sizeof regs[0]; i++) {
        y = x;
        y.dst = regs[i];                                    /* a copy onto it, past the class
                                                             * 클래스를 건너뛰고 그 위치로 복사한다 */
        MUST(ops->start(dma, 6u, &y, 2u) == KW_EGUARD);
        y.dir = KW_DMA_MEM_TO_DEV;                          /* and through it / 클래스를 통해서도 복사한다 */
        MUST(kw_dma_start(dma, 6u, &y) == KW_EGUARD);
        kw_guard_get(&t);
        MUST(t.trips == 2u && t.site == KW_GUARD_SITE_DMA_PASS);
        kw_guard_record = (struct kw_guard_trip){ 0 };
        MUST(kw_dma_start(dma, 6u, &y) == KW_EGUARD);
        kw_guard_get(&t);
        MUST(t.trips == 1u && t.site == KW_GUARD_SITE_DMA && t.start == regs[i] && t.count == sizeof to && kw_dma_status(dma, 6u, NULL) == KW_OK);
        kw_guard_record = (struct kw_guard_trip){ 0 };
    }
    /* A stop writes 0 to a register of the channel: with this number it would be the one of the SPI controller at 0x10.
     * 정지하면 채널 레지스터에 0을 쓴다. 이 번호로는 0x10에 있는 SPI 컨트롤러의 레지스터가 된다. */
    i = (KW_DT_SPI0_REG_BASE - KW_DT_DMA0_REG_BASE - 0x100u) / 0x20u;
    MUST(ops->stop(dma, i, &y.src) == KW_EGUARD && ops->left(dma, i) == 0u && ops->stop(dma, 8u, &y.src) == KW_EGUARD);
    kw_guard_get(&t);
    MUST(t.trips == 3u && t.site == KW_GUARD_SITE_DMA_PASS && t.start == (uint32_t)(uintptr_t)dma && t.count == i);
    kw_guard_record = (struct kw_guard_trip){ 0 };
    MUST(kw_dma_start(dma, 6u, &x) == KW_OK && kw_dma_wait(dma, 6u, 5000u) == KW_OK);     /* the good one is as good as before
         * 정상인 쪽은 여전히 정상이다 */
    MUST(ops->start(dma, 6u, &x, 2u) == KW_EGUARD);
    kw_dma_unmap(to, sizeof to, KW_DMA_FROM_DEVICE, x.dst);
    kw_dma_unmap(from, sizeof from, KW_DMA_TO_DEVICE, x.src);
    MUST(to[0] == from[0] && kw_dma_release(dma, 6u) == KW_OK);
    kw_guard_record = (struct kw_guard_trip){ 0 };
    for (i = 0; i < 3u; i++) {
        const struct kw_device *dev = i < 2u ? nor[i] : dma;

        MUST(dev->drv->probe(dev) == KW_EGUARD && dev->drv->resume(dev) == KW_EGUARD && dev->drv->suspend(dev) == KW_EGUARD);
        kw_guard_get(&t);
        MUST(t.trips == 3u && t.start == (uint32_t)(uintptr_t)dev && t.count == 0x102u && kw_dev_is_ready(dev));
        MUST(t.site == (i < 2u ? KW_GUARD_SITE_SPI_CS : KW_GUARD_SITE_DMA_PASS));
        kw_guard_record = (struct kw_guard_trip){ 0 };
    }
}

/* The free transfers of class spi, beside the driver of the flash chip that hangs on the same bus.
 * 같은 버스에 달린 플래시 칩의 드라이버와 함께 spi 클래스의 자유 전송을 시험한다. */
static void bus(void)
{
    static const struct kw_spi_config cfg = { .hz = 20000000u, .bits = 8, .cs = 1 };
    static const uint8_t ask = 0x9Fu;
    uint8_t id[3] = { 0 };
    const struct kw_spi_buf bufs[] = { { .tx = &ask, .len = 1 }, { .rx = id, .len = sizeof id } };
    uint32_t i;

    for (i = 0; i < 4u; i++) {
        MUST(kw_spi_transfer(&kw_dev_spi0, &cfg, bufs, 2) == KW_OK && id[0] == 0xEFu && id[1] == 0x40u && id[2] == 0x16u);
        MUST(kw_spi_lock(&kw_dev_spi0) == KW_OK);
        id[0] = 0;
        MUST(kw_spi_transfer_held(&kw_dev_spi0, &cfg, bufs, 2) == KW_OK && id[0] == 0xEFu);
        kw_spi_unlock(&kw_dev_spi0);
    }
    MUST(kw_spi_transfer_held(&kw_dev_spi0, &cfg, bufs, 2) == KW_EPERM);
    /* The other controller runs commands of memory chips only.
     * 다른 컨트롤러는 메모리 칩 명령만 실행한다. */
    MUST(kw_spi_transfer(&kw_dev_qspi0, &cfg, bufs, 2) == KW_ENOTSUP);
    closed();
    closed_to_dma();
}

/* Behind the end of a chip of `size` bytes, also where a sum leaves 32 bits or an address the 24 of the command: refused at the
 * entry of the driver, as 32-bit code, too. The last check in front of the chip has had nothing to do.
 * `size`바이트 칩의 끝을 넘어서는 요청은 32비트 코드에서도 드라이버 진입 시 거부한다. 합이 32비트를 벗어나거나 주소가 명령의
 * 24비트를 넘는 경우도 포함한다. 칩 직전의 마지막 검사가 막을 것은 없었다. */
static void refused(const struct kw_device *dev, uint32_t size)
{
    const uint32_t bad[][2] = {
        { size, SECTOR }, { size - SECTOR, 2u * SECTOR }, { 0x01000000u, SECTOR }, { 0x01001000u, SECTOR },
        { SECTOR, 0u - SECTOR }, { 0u - SECTOR, SECTOR }, { 0u - SECTOR, 2u * SECTOR }, { 0, 0x80000000u },
    };
    struct kw_guard_trip t;
    uint32_t i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        MUST(kw_flash_read(dev, bad[i][0], in, bad[i][1]) == KW_EINVAL && kw_flash_write(dev, bad[i][0], out, bad[i][1]) == KW_EINVAL);
        MUST(kw_flash_erase(dev, bad[i][0], bad[i][1]) == KW_EINVAL);
    }
    kw_guard_get(&t);
    MUST(t.trips == 0u);
}

static void flash(const struct kw_device *dev, uint32_t seed)
{
    struct kw_storage_geometry g;
    struct kw_flash_info info;
    uint32_t i;

    MUST(kw_flash_geometry(dev, &g) == KW_OK && g.unit == 1u && g.count == 4u << 20 && g.erase_units == SECTOR);
    MUST(kw_flash_info(dev, &info) == KW_OK);
    MUST(kw_flash_erase(dev, PLACE / SECTOR * SECTOR, SECTOR) == KW_OK);
    fill(out + 1, LENGTH, seed);
    MUST(kw_flash_write(dev, PLACE, out + 1, LENGTH) == KW_OK);
    for (i = 0; i < sizeof in; i++)
        in[i] = 0;
    MUST(kw_flash_read(dev, PLACE, in + 3, LENGTH) == KW_OK && same(in + 3, LENGTH, seed));
    MUST(in[2] == 0u && in[LENGTH + 3u] == 0u);
    MUST(kw_flash_read(dev, PLACE + LENGTH, in, 4) == KW_OK && in[0] == 0xFFu && in[3] == 0xFFu);
    MUST(kw_flash_read(dev, g.count - 1u, in, 2) == KW_EINVAL);
    refused(dev, g.count);
}

static void on_alarm(void *arg)
{
    periods++;
    (void)kw_sem_give((kw_sem_t *)arg);
}

static void times(void)
{
    const struct kw_device *t = &kw_dev_tim0, *w = &kw_dev_wdt0;
    uint32_t begin = kw_hwtimer_read(t), i;

    MUST(kw_hwtimer_get_freq(t) == 1000000u);
    MUST(kw_hwtimer_set_alarm(t, begin + 3000u, on_alarm, &alarm) == KW_OK);
    MUST(kw_sem_take(&alarm, KW_MS(100)) == KW_OK && kw_hwtimer_read(t) - begin >= 3000u && periods == 1u);
    MUST(kw_hwtimer_set_periodic(t, 2000u, on_alarm, &alarm) == KW_OK);
    for (i = 0; i < 4u; i++)
        MUST(kw_sem_take(&alarm, KW_MS(100)) == KW_OK);
    MUST(kw_hwtimer_cancel_alarm(t) == KW_OK);

    MUST((kw_wdt_status(w) & KW_WDT_ST_RUNNING) == 0u && kw_wdt_get_timeout(w) == 2000u);
    MUST(kw_wdt_set_timeout(w, 40) == KW_OK && kw_wdt_start(w) == KW_OK);
    for (i = 0; i < 6u; i++) {                          /* three times as long as it waits / 대기 시간의 3배 */
        (void)kw_thread_sleep(KW_MS(20));
        MUST(kw_wdt_time_left(w) != 0u && kw_wdt_feed(w) == KW_OK);
    }
    MUST(kw_wdt_stop(w) == KW_OK && kw_wdt_status(w) == 0u);
}

static void copy(void)
{
    struct kw_dma_xfer x = { .len = sizeof to, .width = 4u };
    uint32_t i, left = 1u;

    for (i = 0; i < 16u; i++)
        from[i] = 0x01010101u * i;
    MUST(kw_dma_request(&kw_dev_dma0, 7u, 0u, NULL, NULL) == KW_OK);
    x.burst = (uint8_t)kw_dma_burst(&kw_dev_dma0, 4u, 8u);
    MUST(kw_dma_map(from, sizeof from, KW_DMA_TO_DEVICE, &x.src) == KW_OK);
    MUST(kw_dma_map(to, sizeof to, KW_DMA_FROM_DEVICE, &x.dst) == KW_OK);
    MUST(kw_dma_start(&kw_dev_dma0, 7u, &x) == KW_OK && kw_dma_wait(&kw_dev_dma0, 7u, 5000u) == KW_OK);
    MUST(kw_dma_stop(&kw_dev_dma0, 7u, &left) == KW_OK && left == 0u);
    kw_dma_unmap(to, sizeof to, KW_DMA_FROM_DEVICE, x.dst);
    kw_dma_unmap(from, sizeof from, KW_DMA_TO_DEVICE, x.src);
    for (i = 0; i < 16u; i++)
        MUST(to[i] == 0x01010101u * i);
    MUST(kw_dma_release(&kw_dev_dma0, 7u) == KW_OK);
}

/* Whole cache lines at a time, so by DMA in the image whose controllers have channels: out through the data register, and back. The
 * sector is erased; the first 256 bytes are those of flash().
 * 매번 캐시 라인 전체를 전송하므로 컨트롤러에 채널이 있는 이미지에서는 DMA를 쓴다. 데이터 레지스터로 내보냈다가 다시 받는다.
 * 섹터는 지워진 상태이고 첫 256바이트는 flash()의 내용이다. */
static void by_dma(void)
{
    static KW_DMA_BUF(page, 256);
    struct kw_guard_trip t;
    uint32_t i;

    for (i = 0; i < 2u; i++) {
        MUST(kw_flash_read(nor[i], PLACE, page, 256) == KW_OK && same(page, 256, 1u + i));
        fill(page, 256, 9u + i);
        MUST(kw_flash_write(nor[i], PLACE / SECTOR * SECTOR + 0x400u, page, 256) == KW_OK);
        page[0] = page[255] = 0u;
        MUST(kw_flash_read(nor[i], PLACE / SECTOR * SECTOR + 0x400u, page, 256) == KW_OK && same(page, 256, 9u + i));
    }
    kw_guard_get(&t);
    MUST(t.trips == 0u);
}

/* ---- two threads -----------------------------------------------------------------------------------
 * 스레드 두 개 */
/* On the last core: starts the devices, writes lines, then reads its own part of both chips again and again while the first thread erases,
 * programs and reads elsewhere on them.
 * 마지막 코어에서 장치를 시작하고 줄을 쓴다. 이후 첫 스레드가 두 칩의 다른 영역을 지우고 프로그램하고 읽는 동안 각 칩의 자기
 * 영역을 계속 읽는다. */
static void other_thread(void *arg)
{
    uint32_t i;

    (void)arg;
    MUST(kw_dev_init(1) == 0);
    used_start = USED(other_t, other_stack);
    (void)kw_sem_give(&done);
    MUST(kw_sem_take(&go, KW_FOREVER) == KW_OK);
    lines('b');
    (void)kw_sem_give(&done);
    MUST(kw_sem_take(&go, KW_FOREVER) == KW_OK);
    for (i = 0; i < 2u; i++) {
        fill(others, sizeof others, 40u + i);
        MUST(kw_flash_write(nor[i], OTHERS, others, sizeof others) == KW_OK);
    }
    do {
        for (i = 0; i < 2u; i++)
            MUST(kw_flash_read(nor[i], OTHERS, others, sizeof others) == KW_OK && same(others, sizeof others, 40u + i));
        passes++;
        (void)kw_thread_sleep(1);
    } while (!flash_ended);
    (void)kw_sem_give(&done);
}

static void main_thread(void *arg)
{
    uint32_t i;

    (void)arg;
    MUST(kw_sem_take(&done, KW_FOREVER) == KW_OK);      /* the devices are there / 장치가 존재한다 */
    stage = CLOCK;
    clocks();
    stage = LINES;
    (void)kw_sem_give(&go);
    lines('a');
    MUST(kw_sem_take(&done, KW_FOREVER) == KW_OK && kw_serial_flush(&kw_dev_uart0, 100) == KW_OK);
    stage = ECHO;
    echo();
    MUST(kw_serial_flush(&kw_dev_uart0, 100) == KW_OK);
    stage = BUS;
    bus();
    used_before = USED(main_t, main_stack);
    stage = FLASH;
    (void)kw_sem_give(&go);
    /* Each chip once. The two writes of the other thread wait for an erase each if they come behind it: then it has just begun
     * to read, and there are more rounds. One call only: a second one would change the stack that is measured here.
     * 칩마다 한 번씩 한다. 다른 스레드의 쓰기 두 번이 지우기 뒤에 오면 각각 지우기가 끝날 때까지 기다린다. 이때는 다른
     * 스레드가 막 읽기를 시작했으므로 여러 번 더 반복한다. 두 번째 호출은 여기서 측정하는 스택을 바꾸므로 한 번만 호출한다. */
    for (i = 0; i < 2u || (i < 6u && passes < 2u); i++)
        flash(nor[i & 1u], 1u + (i & 1u));
    used_flash = USED(main_t, main_stack);
    flash_ended = 1;
    MUST(kw_sem_take(&done, KW_FOREVER) == KW_OK && passes > 1u);
    stage = TIME;
    times();
    stage = COPY;
    copy();
    by_dma();
    MUST(kw_pm_suspend() == KW_OK);
    MUST(kw_flash_read(nor[0], PLACE, in, 1) == KW_ENODEV && kw_serial_write(&kw_dev_uart0, "x", 1) == KW_ENODEV);
    stage = ASLEEP;
    while (stage != AWAKE)
        (void)kw_thread_sleep(1);
    MUST(kw_pm_resume() == 0);
    for (i = 0; i < 2u; i++)
        MUST(kw_flash_read(nor[i], PLACE, in, LENGTH) == KW_OK && same(in, LENGTH, 1u + i));
    MUST(kw_serial_write(&kw_dev_uart0, "end\n", 4) == 4 && kw_serial_flush(&kw_dev_uart0, 100) == KW_OK);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_dev_init(0) == 0);
    kw_sem_init(&go, 0, 0);
    kw_sem_init(&done, 0, 0);
    kw_sem_init(&alarm, 0, 0);
    (void)kw_thread_create(&main_t, "main", main_thread, NULL, main_stack, sizeof main_stack, 5, KW_CORE(0));
    (void)kw_thread_create(&other_t, "other", other_thread, NULL, other_stack, sizeof other_stack, 5,
                           KW_CORE(KW_CFG_NUM_CORES - 1));
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

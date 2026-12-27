/* The table of port_drv, level 4 of a port: the drivers of the board, what the start hands over, what a reset leaves. The items
 * of a class use the first device of it, or the one that port_fixture.h of the board names (port_fix.h lists the names).
 * 포트 레벨 4에 해당하는 port_drv 테이블이다. 보드 드라이버, 기동 시 넘겨받은 내용, 리셋 후 남은 내용을 검사한다. 클래스별
 * 항목은 첫 장치 또는 보드 port_fixture.h가 지정한 장치를 쓴다(이름 목록은 port_fix.h). */
#include "../port.h"
#include "port_fix.h"
#include <kw/boot.h>
#include <kw/console.h>
#include <kw/crash.h>
#if KW_CFG_UPDATE
#include <kw/update.h>
#endif

/* Why an item of a class does not run: no such device on the board, or nobody has said how to try it.
 * 클래스 항목을 실행하지 않는 이유는 보드에 해당 장치가 없거나 시험 방법을 지정하지 않았기 때문이다. */
#define NO_DEVICE  { PORT_SKIP(PORT_SKIP_HARDWARE); }
#define NO_FIXTURE(class) { PORT_SKIP(PORT_FIX_ABSENT_##class ? PORT_SKIP_HARDWARE : PORT_SKIP_FIXTURE); }

#if KW_CFG_DRIVER_MODEL && KW_DT_NUM_DEVICES > 0
/* Device number `n` of a class that is ready, NULL behind the last one.
 * 클래스에서 준비된 n번 장치다. 마지막 장치 뒤는 NULL이다. */
static __attribute__((unused)) const struct kw_device *device_of(uint32_t class, uint32_t n)
{
    uint32_t i;

    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        if (kw_dev_class[i] == class && kw_dev_is_ready(kw_devices[i]) && n-- == 0u)
            return kw_devices[i];
    return NULL;
}
#define HAVE(class) (KW_DT_CLASS_##class > 0)
#else
#define HAVE(class) 0
#endif

static uint32_t work[2][256 / 4] __attribute__((aligned(32), unused));      /* a device may write here: whole cache lines
     * 장치가 여기에 쓸 수 있어 캐시 라인 전체를 사용한다. */

static uint8_t __attribute__((unused)) pattern(uint32_t seed, uint32_t i) { return (uint8_t)(seed + i * 7u + (i >> 5)); }

static void __attribute__((unused)) fill(void *buf, uint32_t len, uint32_t seed)
{
    uint8_t *b = buf;
    uint32_t i;

    for (i = 0; i < len; i++)
        b[i] = pattern(seed, i);
}

static int __attribute__((unused)) filled(const void *buf, uint32_t len, uint32_t seed)
{
    const uint8_t *b = buf;
    uint32_t i;

    for (i = 0; i < len && b[i] == pattern(seed, i); i++)
        ;
    return i == len;
}

/* ---- serial ------------------------------------------------------------------------------------------
 * ---- 직렬 장치 */
#if HAVE(SERIAL)
#include <kw/drivers/serial.h>
#endif

static void item_serial_loopback(void)
#if !HAVE(SERIAL)
NO_DEVICE
#elif !defined(PORT_FIX_UART_LOOPBACK)
NO_FIXTURE(SERIAL)
#else
{
    const struct kw_device *dev = PORT_FIX_UART_LOOPBACK;
    uint8_t *out = (uint8_t *)work[0], *in = (uint8_t *)work[1];
    uint32_t round, got;
    int n;

    PORT_NEED(kw_dev_is_ready(dev));
    while (kw_serial_read(dev, in, 64, 0) > 0)                  /* noise from before / 이전부터 남은 잡음 */
        ;
    for (round = 0; round < 4u; round++) {
        fill(out, 64, round * 85u);                             /* 0x00, 0x55, 0xAA, 0xFF and what follows them
                                                                 * 0x00, 0x55, 0xAA, 0xFF와 그 뒤에 오는 값 */
        fill(in, 64, ~round);
        for (got = 0; got < 64u; got += 16u) {                  /* no more than the smallest FIFO holds
                                                                 * 가장 작은 FIFO의 용량을 넘지 않는다. */
            uint32_t have = 0;

            PORT_NEED(kw_serial_write(dev, out + got, 16) == 16);
            while (have < 16u && (n = kw_serial_read(dev, in + got + have, 16u - have, KW_MS(200) + PORT_LATE)) > 0)
                have += (uint32_t)n;
            PORT_NEED(have == 16u);
        }
        PORT_CHECK(filled(in, 64, round * 85u));
    }
}
#endif

/* ---- i2c -----------------------------------------------------------------------------------------------
 * ---- I2C 검사 */
#if HAVE(I2C)
#include <kw/drivers/i2c.h>
#endif

static void item_i2c_probe(void)
#if !HAVE(I2C)
NO_DEVICE
#elif !defined(PORT_FIX_I2C_BUS)
NO_FIXTURE(I2C)
#else
{
    uint8_t value;

    PORT_NEED(kw_dev_is_ready(PORT_FIX_I2C_BUS));
    PORT_CHECK(kw_i2c_read(PORT_FIX_I2C_BUS, PORT_FIX_I2C_ADDR, &value, 1) == KW_OK);
}
#endif

static void item_i2c_read(void)
#if !HAVE(I2C)
NO_DEVICE
#elif !defined(PORT_FIX_I2C_BUS) || !defined(PORT_FIX_I2C_REG)
NO_FIXTURE(I2C)
#else
{
    uint8_t reg = PORT_FIX_I2C_REG, first = 0, second = 0;

    PORT_NEED(kw_i2c_write_read(PORT_FIX_I2C_BUS, PORT_FIX_I2C_ADDR, &reg, 1, &first, 1) == KW_OK);
    PORT_NEED(kw_i2c_write_read(PORT_FIX_I2C_BUS, PORT_FIX_I2C_ADDR, &reg, 1, &second, 1) == KW_OK);
    PORT_CHECK(first == second);
#ifdef PORT_FIX_I2C_VALUE
    PORT_CHECK(first == PORT_FIX_I2C_VALUE);
#endif
}
#endif

/* ---- storage ---------------------------------------------------------------------------------------------
 * ---- 저장장치 */
#if KW_CFG_STORAGE && KW_CFG_DRIVER_MODEL && KW_DT_NUM_PARTITIONS > 0 && defined(PORT_FIX_FLASH_INDEX)
#define HAVE_SCRATCH 1
#include <kw/storage.h>

/* Erases, writes and reads back the beginning of the scratch partition with number `index`, if it lies on a device of `class`;
 * then once more with other data, which shows that the first data did not come from an earlier run.
 * 번호가 index인 임시 파티션이 class에 속하는 장치에 있으면 시작 부분을 지우고 쓴 뒤 다시 읽는다. 다른 데이터로 한 번 더
 * 실행해 처음 읽은 값이 이전 실행에서 남은 것이 아님을 확인한다. */
static void scratch(uint32_t index, uint32_t class)
{
    const struct kw_partition *p = kw_part_find(index);
    struct kw_storage_geometry g;
    uint32_t round, units, bytes, at, i;
    static uint8_t block[2][512] __attribute__((aligned(32)));

    if (p == NULL || kw_storage[p->storage]->drv == NULL)
        PORT_SKIP(PORT_SKIP_FIXTURE);
    for (i = 0; i < KW_DT_NUM_DEVICES && kw_devices[i] != kw_storage[p->storage]; i++)
        ;
    if (i == KW_DT_NUM_DEVICES || kw_dev_class[i] != class)
        PORT_SKIP(PORT_SKIP_FIXTURE);                           /* the partition is on a medium of another kind
                                                                 * 파티션이 다른 종류의 매체에 있다. */
    PORT_NEED(kw_part_geometry(p, &g) == KW_OK);
    units = g.unit >= 512u ? 1u : 512u / g.unit;
    bytes = units * g.unit;
    PORT_NEED(bytes == 512u && g.count >= 4u * units);
    for (round = 0; round < 2u; round++) {
        if (g.erase_units != 0u) {
            PORT_NEED(kw_part_erase(p, 0, g.erase_units) == KW_OK);
            PORT_NEED(kw_part_read(p, 0, block[1], units) == KW_OK);
            if (class == KW_CLASS_FLASH)                        /* what an erased block of another medium reads is its own business
                                                                 * 다른 매체에서 지운 블록의 읽기 값은 해당 매체에 따라 다르다. */
                for (i = 0; i < 512u; i++)
                    PORT_NEED(block[1][i] == 0xFFu);
        }
        for (at = 0; at < 4u; at++) {
            fill(block[0], 512, round * 16u + at + 1u);
            PORT_NEED(kw_part_write(p, at * units, block[0], units) == KW_OK);
        }
        PORT_CHECK(kw_part_sync(p) == KW_OK);
        for (at = 0; at < 4u; at++) {
            fill(block[1], 512, 0u);
            PORT_NEED(kw_part_read(p, at * units, block[1], units) == KW_OK);
            PORT_CHECK(filled(block[1], 512, round * 16u + at + 1u));
        }
    }
}
#else
#define HAVE_SCRATCH 0
#endif

#if HAVE(FLASH)
#include <kw/drivers/flash.h>
#endif

static void item_spi_nor_id(void)
#if !HAVE(FLASH)
NO_DEVICE
#elif !defined(PORT_FIX_NOR_JEDEC)
NO_FIXTURE(FLASH)
#else
{
    const struct kw_device *dev = device_of(KW_CLASS_FLASH, 0);
    struct kw_flash_info fi;

    PORT_NEED(dev != NULL);
    PORT_NEED(kw_flash_info(dev, &fi) == KW_OK);
    PORT_CHECK(((uint32_t)fi.id[0] << 16 | (uint32_t)fi.id[1] << 8 | fi.id[2]) == PORT_FIX_NOR_JEDEC);
}
#endif

static void item_flash_rw(void)
#if !HAVE(FLASH)
NO_DEVICE
#elif !HAVE_SCRATCH
NO_FIXTURE(FLASH)
#else
{
    scratch(PORT_FIX_FLASH_INDEX, KW_CLASS_FLASH);
}
#endif

static void item_block_rw(void)
#if !HAVE(BLOCK)
NO_DEVICE
#elif !HAVE_SCRATCH
NO_FIXTURE(BLOCK)
#else
{
    scratch(PORT_FIX_BLOCK_INDEX, KW_CLASS_BLOCK);
}
#endif

#if HAVE(MMC) && KW_CFG_EMMC
#include <kw/emmc.h>
#endif

static void item_mmc_cid(void)
#if !HAVE(MMC)
NO_DEVICE
#elif !KW_CFG_EMMC || !defined(PORT_FIXTURE_H)
NO_FIXTURE(MMC)
#else
{
    const struct kw_device *dev = device_of(KW_CLASS_MMC, 0);
    struct kw_emmc_info info;

    PORT_NEED(dev != NULL);
    PORT_NEED(kw_emmc_get_info(dev, &info) == KW_OK);
    PORT_CHECK((info.cid[0] | info.cid[1] | info.cid[2] | info.cid[3]) != 0u);
    PORT_CHECK((info.cid[1] & info.cid[2] & info.cid[3]) != 0xFFFFFFFFu);
}
#endif

static void item_mmc_rw(void)
#if !HAVE(MMC)
NO_DEVICE
#elif !HAVE_SCRATCH || !KW_CFG_EMMC
NO_FIXTURE(MMC)
#else
{
    scratch(PORT_FIX_MMC_INDEX, KW_CLASS_MMC);
}
#endif

/* ---- spmi, clock, timer, watchdog, dma -----------------------------------------------------------------------
 * ---- SPMI, 클록, 타이머, 워치독, DMA */
#if HAVE(SPMI)
#include <kw/drivers/spmi.h>
#endif

static void item_spmi_read(void)
#if !HAVE(SPMI)
NO_DEVICE
#elif !defined(PORT_FIX_SPMI_BUS)
NO_FIXTURE(SPMI)
#else
{
    uint8_t value = 0;

    PORT_NEED(kw_dev_is_ready(PORT_FIX_SPMI_BUS));
    PORT_NEED(kw_spmi_read(PORT_FIX_SPMI_BUS, PORT_FIX_SPMI_SID, PORT_FIX_SPMI_REG, &value, 1) == KW_OK);
#ifdef PORT_FIX_SPMI_VALUE
    PORT_CHECK(value == PORT_FIX_SPMI_VALUE);
#endif
}
#endif

#if HAVE(CLOCK)
#include <kw/drivers/clock.h>
#endif

/* The number of a clock belongs to its controller, and nobody lists them: the item looks at the first 64.
 * 클록 번호는 컨트롤러마다 다르고 목록이 없어 처음 64개를 살펴본다. */
static void item_clock_rates(void)
#if !HAVE(CLOCK)
NO_DEVICE
#else
{
    const struct kw_device *dev;
    uint32_t n, id, known;

    PORT_CHECK(device_of(KW_CLASS_CLOCK, 0) != NULL);
    for (n = 0; (dev = device_of(KW_CLASS_CLOCK, n)) != NULL; n++) {
        for (id = known = 0; id < 64u; id++) {
            uint32_t hz = kw_clkdev_get_rate(dev, id);

            known += hz != 0u;
            PORT_CHECK(hz == kw_clkdev_get_rate(dev, id));      /* nobody changes a rate here
                                                                 * 여기서는 아무도 주파수를 바꾸지 않는다. */
        }
        PORT_CHECK(known != 0u);
    }
}
#endif

#if HAVE(TIMER)
#include <kw/drivers/timer.h>
static kw_sem_t alarm;
static volatile uint32_t alarm_count;

static void on_alarm(void *arg)
{
    alarm_count = kw_hwtimer_read(arg);
    (void)kw_sem_give(&alarm);
}
#endif

/* Never early, by the counter itself; not late, by the clock of the kernel.
 * 카운터 자체로 너무 일찍 끝나지 않는지, 커널 시계로 늦지 않는지 본다. */
static void item_timer_alarm(void)
#if !HAVE(TIMER)
NO_DEVICE
#else
{
    const struct kw_device *dev;
    uint32_t n = 0, start, wait;

    do
        dev = device_of(KW_CLASS_TIMER, n++);
#ifdef KW_DT_SYSTEM_TIMER
    while (dev == KW_DT_SYSTEM_TIMER);                          /* its alarm belongs to the kernel / 이 알람은 커널 소유다. */
#else
    while (0);
#endif
    if (dev == NULL)
        PORT_SKIP(PORT_SKIP_HARDWARE);
    PORT_NEED(kw_hwtimer_get_freq(dev) != 0u);
    kw_sem_init(&alarm, 0, 1);
    wait = kw_hwtimer_us_to_counts(dev, 10000);
    PORT_NEED(wait != 0u);
    start = kw_hwtimer_read(dev);
    PORT_NEED(kw_hwtimer_set_alarm(dev, start + wait, on_alarm, (void *)(uintptr_t)dev) == KW_OK);
    PORT_CHECK(kw_sem_take(&alarm, KW_MS(10) + 1u + PORT_LATE) == KW_OK);
    PORT_CHECK(alarm_count - start >= wait && alarm_count - start < 2u * wait);
    PORT_CHECK(kw_hwtimer_cancel_alarm(dev) == KW_OK);
}
#endif

#if HAVE(WATCHDOG)
#include <kw/drivers/watchdog.h>
#define WDT_MS 500u
static kw_timer_t feeder;               /* runs if the watchdog cannot be stopped / 워치독을 멈출 수 없을 때 실행한다. */
static uint8_t feeding;

static void feed(void *dev) { (void)kw_wdt_feed(dev); }

/* The first watchdog of the board, NULL if it is not ours: during a trial start it belongs to the stage that has started it.
 * 보드의 첫 워치독이다. 우리 것이 아니면 NULL이다. 시험 부팅 중에는 워치독을 시작한 단계가 소유한다. */
static const struct kw_device *watchdog(void) { return kw_boot_trial_pending() ? NULL : device_of(KW_CLASS_WATCHDOG, 0); }
#endif

static void item_wdt_feed(void)
#if !HAVE(WATCHDOG)
NO_DEVICE
#else
{
    const struct kw_device *dev = watchdog();
    uint32_t i, limit;

    if (dev == NULL)
        PORT_SKIP(PORT_SKIP_HARDWARE);
    PORT_NEED(kw_wdt_set_timeout(dev, WDT_MS) == KW_OK);
    PORT_NEED(kw_wdt_start(dev) == KW_OK);
    limit = kw_wdt_get_timeout(dev);
    for (i = 0; i < 15u; i++) {                                 /* three times as long as the watchdog waits
                                                                 * 워치독 대기 시간의 3배 */
        (void)kw_thread_sleep(KW_MS(100));
        PORT_CHECK(kw_wdt_feed(dev) == KW_OK);
    }
    PORT_CHECK(limit == 0u || limit >= WDT_MS);
    if (kw_wdt_stop(dev) != KW_OK) {                            /* cannot be stopped: somebody feeds it from now on
                                                                 * 멈출 수 없으므로 이제부터 누군가 계속 갱신한다. */
        kw_timer_init(&feeder, feed, (void *)(uintptr_t)dev);
        PORT_CHECK(kw_timer_start(&feeder, KW_MS(100), KW_MS(100)) == KW_OK);
        feeding = 1;
    }
}
#endif

/* The chip comes back, and the information block names the watchdog.
 * 칩이 다시 기동하고 정보 블록에 워치독이 원인으로 표시된다. */
static void item_wdt_reset(void)
#if !HAVE(WATCHDOG)
NO_DEVICE
#elif !defined(PORT_FIXTURE_H)
NO_FIXTURE(WATCHDOG)
#elif !defined(PORT_FIX_WDT_MAY_RESET)
{
    PORT_SKIP(PORT_SKIP_OPERATOR);
}
#else
{
    const struct kw_device *dev = watchdog();

    if (dev == NULL)
        PORT_SKIP(PORT_SKIP_HARDWARE);
    if (port_phase() == 0u) {
        if (!port_before_reset())
            return;
        if (feeding != 0u)
            (void)kw_timer_stop(&feeder);
        PORT_CHECK(kw_wdt_set_timeout(dev, WDT_MS) == KW_OK);
        PORT_CHECK(kw_wdt_start(dev) == KW_OK);
        (void)kw_thread_sleep(KW_MS(4u * WDT_MS) + PORT_LATE);
        port_no_reset();
        PORT_CHECK(port_phase() != 0u);                         /* still here / 아직 여기에 있다. */
        (void)kw_wdt_stop(dev);
        return;
    }
    PORT_CHECK(kw_boot_info()->reset == KW_BOOT_RESET_WATCHDOG);
}
#endif

#if HAVE(DMA)
#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#endif

static void item_dma_copy(void)
#if !HAVE(DMA)
NO_DEVICE
#else
{
    const struct kw_device *dev = device_of(KW_CLASS_DMA, 0);
    struct kw_dma_xfer x = { .len = sizeof work[0], .dir = KW_DMA_MEM_TO_MEM, .width = 4 };
    uint32_t chan, round;
    int e = KW_EBUSY;

    PORT_NEED(dev != NULL);
    for (chan = 0; chan < 32u && e == KW_EBUSY; chan++)         /* drivers have claimed theirs
                                                                 * 드라이버들이 자기 몫을 확보했다. */
        e = kw_dma_request(dev, chan, 0, NULL, NULL);
    PORT_NEED(e == KW_OK);
    chan--;
    for (round = 1; round < 3u; round++) {
        fill(work[0], sizeof work[0], round);
        fill(work[1], sizeof work[1], ~round);
        PORT_NEED(kw_dma_map(work[0], x.len, KW_DMA_TO_DEVICE, &x.src) == KW_OK);
        PORT_NEED(kw_dma_map(work[1], x.len, KW_DMA_FROM_DEVICE, &x.dst) == KW_OK);
        PORT_CHECK(kw_dma_start(dev, chan, &x) == KW_OK);
        PORT_CHECK(kw_dma_wait(dev, chan, 100000) == KW_OK);
        kw_dma_unmap(work[1], x.len, KW_DMA_FROM_DEVICE, x.dst);
        kw_dma_unmap(work[0], x.len, KW_DMA_TO_DEVICE, x.src);
        PORT_CHECK(filled(work[1], sizeof work[1], round));
        PORT_CHECK(filled(work[0], sizeof work[0], round));
    }
    PORT_CHECK(kw_dma_release(dev, chan) == KW_OK);
}
#endif

/* ---- the start of the chip -----------------------------------------------------------------------------------
 * ---- 칩 기동 */
static void item_chain_info(void)
{
#if !KW_CFG_BOOT
    PORT_SKIP(PORT_SKIP_OPTION);
#else
    const struct kw_boot_info *info = kw_boot_info();

    if (info == NULL)
        PORT_SKIP(PORT_SKIP_HARDWARE);
#ifdef KW_BOOT_CHIP_ID
    PORT_CHECK(info->rom >> 16 == KW_BOOT_CHIP_ID);
#endif
    PORT_CHECK(info->bl1_slot == 0u || (info->bl1_version != 0u && info->bl1_how != KW_BOOT_HOW_NONE));
#endif
}

static void item_chain_slots(void)
{
#if !KW_CFG_UPDATE
    PORT_SKIP(PORT_SKIP_OPTION);
#else
    PORT_CHECK(kw_update_init() == KW_OK);
#endif
}

/* A bit that the stages before the firmware hand on without looking at it.
 * 펌웨어 이전 단계들이 확인하지 않고 그대로 넘기는 비트다. */
static void item_chain_request(void)
{
#if !KW_CFG_BOOT
    PORT_SKIP(PORT_SKIP_OPTION);
#else
    if (port_phase() == 0u) {
        if (!port_before_reset())
            return;
        PORT_CHECK(kw_boot_request(KW_BOOT_REQ_NO_MODULES, 0) == KW_OK);
        kw_arch_reset();
    }
    PORT_CHECK(kw_boot_info()->reset == KW_BOOT_RESET_SOFTWARE);
    PORT_CHECK((kw_boot_request_bits() & KW_BOOT_REQ_NO_MODULES) != 0u);
#endif
}

static void item_crash_retain(void)
{
#if !KW_CFG_CRASH_RECORD
    PORT_SKIP(PORT_SKIP_OPTION);
#else
    const struct kw_crash_head *head;

    if (port_phase() == 0u) {
        if (!port_before_reset())
            return;
        (void)kw_crash_clear();                                 /* the first record of a run stands
                                                                 * 해당 실행의 첫 기록이 유지된다. */
        kw_crash_capture(KW_CRASH_PANIC, 0, NULL, "port", 0x600DC0DEu, 0);
        kw_arch_reset();
    }
    head = kw_crash_get(NULL);
    PORT_NEED(head != NULL);
    PORT_CHECK(head->cause == KW_CRASH_PANIC && head->aux[0] == 0x600DC0DEu);
    PORT_CHECK(head->name[0] == 'p' && head->name[3] == 't' && head->name[4] == '\0');
    PORT_CHECK(kw_crash_clear() == KW_OK);
#endif
}

const struct port_test port_tests[] = {
    PORT_TEST(4, "serial.loopback", item_serial_loopback),
    PORT_TEST(4, "i2c.probe", item_i2c_probe),
    PORT_TEST(4, "i2c.read", item_i2c_read),
    PORT_TEST(4, "spi.nor_id", item_spi_nor_id),
    PORT_TEST(4, "flash.rw", item_flash_rw),
    PORT_TEST(4, "block.rw", item_block_rw),
    PORT_TEST(4, "mmc.cid", item_mmc_cid),
    PORT_TEST(4, "mmc.rw", item_mmc_rw),
    PORT_TEST(4, "spmi.read", item_spmi_read),
    PORT_TEST(4, "clock.rates", item_clock_rates),
    PORT_TEST(4, "timer.alarm", item_timer_alarm),
    PORT_TEST(4, "dma.copy", item_dma_copy),
    PORT_TEST(4, "chain.info", item_chain_info),
    PORT_TEST(4, "chain.slots", item_chain_slots),
    /* From here on items that reset the chip: whatever is above has its result before the first reset.
     * 여기부터 칩을 리셋하는 항목이다. 앞의 항목은 첫 리셋 전에 결과가 나온다. */
    PORT_TEST(4, "wdt.feed", item_wdt_feed),
    PORT_TEST(4, "wdt.reset", item_wdt_reset),
    PORT_TEST(4, "chain.request", item_chain_request),
    PORT_TEST(4, "crash.retain", item_crash_retain),
};
const unsigned port_num_tests = sizeof port_tests / sizeof port_tests[0];
_Static_assert(sizeof port_tests / sizeof port_tests[0] <= PORT_MAX_TESTS, "raise PORT_MAX_TESTS");

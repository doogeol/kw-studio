/* The worked example of doc/drivers.md on the real kernel: class core, driver and user as the document prints them,
 * against a model of the invented hardware. The driver core is played by the test.
 * 실제 커널에서 doc/drivers.md의 예제를 실행한다. 문서에 나온 클래스 코어, 드라이버와 사용자 코드를 그대로 가상 하드웨어
 * 모델에 연결한다. 드라이버 코어 역할은 테스트가 맡는다. */
#include "../drv_test_names.h"
#include "../../../drivers/core/kw_drv_wait.c"
#include "digest/digest_core.c"
#include "digest/xdigest.c"
#include "app/check_image.c"

#include <pthread.h>
#include "kw_test_pool.h"

/* ---- the hardware -------------------------------------------------------------------------------------
 * 하드웨어 */
#define BASE 0x4000C000u

static pthread_mutex_t hw_lock = PTHREAD_MUTEX_INITIALIZER;     /* the unit does one thing at a time
                                                                 * 장치는 한 번에 한 작업만 한다. */
static uint32_t ctrl, src, len_reg, status, sum_reg, id_reg = XD_ID_VALUE;
static uint32_t running;            /* an operation was started and has not completed / 작업을 시작했지만 아직 끝나지 않았다. */
static uint32_t starts, clock_on, clock_fails;
static uint32_t violations;         /* accesses that real hardware would answer with a fault or with garbage
                                     * 실제 하드웨어라면 폴트나 잘못된 값으로 응답할 접근 */
static uint32_t bus_error;          /* the next operation ends with an error / 다음 작업이 오류로 끝난다. */
static uint32_t stuck;              /* operations do not complete / 작업이 완료되지 않는다. */

/* Live mappings. A bus address is a handle here, because a host pointer does not fit into 32 bits.
 * 유효한 매핑이다. 호스트 포인터가 32비트에 들어가지 않아 여기서는 버스 주소를 핸들로 쓴다. */
static const void *mapped;
static uint32_t mapped_len, maps;
#define BUS 0x20000100u

uint32_t t_bus_read(uintptr_t addr, uint32_t width)
{
    uint32_t v = 0;

    pthread_mutex_lock(&hw_lock);
    violations += width != 4u || !clock_on;
    switch (addr - BASE) {
    case XD_ID:     v = id_reg; break;
    case XD_CTRL:   v = ctrl; break;
    case XD_STATUS: v = status; break;
    case XD_SUM:    v = sum_reg; violations += running; break;
    default:        violations++; break;
    }
    pthread_mutex_unlock(&hw_lock);
    return v;
}

void t_bus_write(uintptr_t addr, uint32_t width, uint32_t value)
{
    pthread_mutex_lock(&hw_lock);
    violations += width != 4u || !clock_on;
    switch (addr - BASE) {
    case XD_CTRL:   ctrl = value; if (!(value & XD_CTRL_EN)) running = 0; break;
    case XD_SRC:    src = value; violations += running; break;
    case XD_LEN:    len_reg = value; violations += running; break;
    case XD_SUM:    sum_reg = value; violations += running; break;
    case XD_STATUS: status &= ~value; break;
    case XD_START:
        violations += running || !(ctrl & XD_CTRL_EN) || mapped == NULL || src != BUS || len_reg > mapped_len;
        running = 1;
        starts++;
        break;
    default:        violations++; break;
    }
    pthread_mutex_unlock(&hw_lock);
}

void t_busy_wait(uint32_t us) { (void)us; }

/* The operation in progress, if there is one, completes. Returns 1 if the interrupt line is raised.
 * 진행 중인 작업이 있으면 완료한다. 인터럽트 선이 올라가면 1을 반환한다. */
static int hw_complete(void)
{
    uint32_t i, done_now;

    pthread_mutex_lock(&hw_lock);
    done_now = running && !stuck;
    if (done_now) {
        running = 0;
        status |= bus_error ? XD_STATUS_ERR : XD_STATUS_DONE;
        for (i = 0; !bus_error && i < len_reg; i++)
            sum_reg += ((const uint8_t *)mapped)[i];
        bus_error = 0;
    }
    pthread_mutex_unlock(&hw_lock);
    return done_now && (ctrl & XD_CTRL_IRQ_EN) != 0u;
}

int t_dma_map(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t *bus)
{
    if ((((uintptr_t)buf | len) & (KW_DMA_ALIGN - 1u)) != 0u || len == 0u)
        return KW_EINVAL;
    pthread_mutex_lock(&hw_lock);
    violations += mapped != NULL || dir != KW_DMA_TO_DEVICE;
    mapped = buf;
    mapped_len = len;
    maps++;
    pthread_mutex_unlock(&hw_lock);
    *bus = BUS;
    return KW_OK;
}

void t_dma_unmap(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t bus)
{
    pthread_mutex_lock(&hw_lock);
    violations += buf != mapped || len != mapped_len || dir != KW_DMA_TO_DEVICE || bus != BUS || running;
    mapped = NULL;
    pthread_mutex_unlock(&hw_lock);
}

/* ---- its clock ------------------------------------------------------------------------------------------
 * 장치의 클록 */
static int clk_enable(const struct kw_device *dev, uint32_t id)
{
    (void)dev;
    if (clock_fails)
        return KW_EIO;
    violations += id != 12u || clock_on;
    clock_on = 1;
    return KW_OK;
}
static int clk_disable(const struct kw_device *dev, uint32_t id)
{
    (void)dev;
    violations += id != 12u || !clock_on;
    clock_on = 0;
    return KW_OK;
}
static uint32_t clk_get_rate(const struct kw_device *dev, uint32_t id) { (void)dev; (void)id; return 1000000u; }

static const struct kw_clock_ops clk_ops = { .enable = clk_enable, .disable = clk_disable, .get_rate = clk_get_rate };
static const struct kw_driver clk_drv = { .api = &clk_ops };
static struct kw_devstate clk_state = { .state = KW_DEV_READY };
static const struct kw_device clkc = { &clk_ops, NULL, NULL, &clk_state, &clk_drv };

/* ---- the driver core and the generated device ------------------------------------------------------------
 * 드라이버 코어와 생성된 장치 */
#if KW_CFG_DRIVER_MODULES
int t_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return drv == &kw_drv_xdigest && compat == KW_DT_COMPAT_XDIGEST ? KW_OK : KW_EINVAL;
}
#endif

static const struct xdigest_cfg cfg = { .res = { BASE, { &clkc, 12 } }, .burst = 4 };
static struct xdigest_data data;
static struct kw_devstate state;
const struct kw_device kw_dev_digest0 = { &xdigest_api, &cfg, &data, &state, &kw_drv_xdigest };      /* as the generator writes it
     * 생성기가 쓰는 그대로 */
#define DEV (&kw_dev_digest0)

/* probe() or resume(), then the lines go on, as the driver core does it.
 * 드라이버 코어처럼 probe() 또는 resume() 뒤에 선을 켠다. */
static int bring_up(int (*fn)(const struct kw_device *dev))
{
    int r;

    state.state = KW_DEV_STARTING;
    r = fn(DEV);
    state.state = r == KW_OK ? KW_DEV_READY : KW_DEV_FAILED;
    state.flags = 0;
    return r;
}

static int take_down(void)
{
    int r;

    state.state = KW_DEV_STOPPING;
    r = DEV->drv->suspend(DEV);
    state.state = r == KW_OK ? KW_DEV_SUSPENDED : KW_DEV_READY;
    state.flags = 0;
    return r;
}

/* ---- tests ------------------------------------------------------------------------------------------------
 * 테스트 */
static uint8_t block[300] __attribute__((aligned(64)));

static uint32_t expected(const uint8_t *p, uint32_t len, uint32_t sum)
{
    while (len-- != 0u)
        sum += *p++;
    return sum;
}

/* With its lines off the driver polls: every look of its handler lets the hardware finish first.
 * 선이 꺼져 있으면 드라이버가 폴링한다. 핸들러가 확인할 때마다 하드웨어가 먼저 완료할 수 있게 한다. */
static int polled_isr(const struct kw_device *dev)
{
    (void)hw_complete();
    return xdigest_isr(dev);
}

static void isr_entry(void *arg)
{
    (void)arg;
    (void)xdigest_isr(DEV);
}

static uint32_t device_over;

/* With its lines on, operations end by an interrupt on core 0, some time after their start.
 * 선이 켜져 있으면 작업이 시작되고 얼마 뒤 코어 0의 인터럽트로 끝난다. */
static void device_thread(void *arg)
{
    (void)arg;
    while (!__atomic_load_n(&device_over, __ATOMIC_SEQ_CST)) {
        if (hw_complete())
            kw_sim_isr(0, isr_entry, NULL);
        kw_thread_sleep(1);
    }
    kw_sem_give(&done);
}

static void sums(void)
{
    static const uint32_t lens[] = { 1, 3, 4, 63, 64, 65, 130, 256 };
    uint32_t i, off, sum;

    for (i = 0; i < sizeof lens / sizeof lens[0]; i++)
        for (off = 0; off < 5; off++) {
            sum = 0;
            CHECK(kw_digest_sum(DEV, block + off, lens[i], &sum) == KW_OK);
            CHECK(sum == expected(block + off, lens[i], data.seed));
        }
    CHECK(mapped == NULL && violations == 0);
}

static void test_probe(void)
{
    uint32_t i;

    for (i = 0; i < sizeof block; i++)
        block[i] = (uint8_t)(i * 7u + 3u);
    id_reg = 0;
    CHECK(bring_up(DEV->drv->probe) == KW_ENODEV);
    CHECK(clock_on == 0);                           /* undone / 되돌렸다. */
    id_reg = XD_ID_VALUE;
    CHECK(bring_up(DEV->drv->probe) == KW_OK);
    CHECK(clock_on == 1 && ctrl == (XD_CTRL_EN | XD_CTRL_IRQ_EN | (4u << 8)));
    CHECK(DEV->drv->api == DEV->api && DEV->drv->isr != NULL);     /* what registration of a loadable driver asks for
         * 로드 가능한 드라이버를 등록할 때 요구하는 것 */
    CHECK(violations == 0);
}

static void test_blocking(void)
{
    uint32_t sum, before;

    state.flags = KW_DEV_F_IRQ;
    device_over = 0;
    spawn("device", device_thread, NULL, 9, KW_AFFINITY_ANY);
    sums();
    CHECK(kw_digest_set_seed(DEV, 1000) == KW_OK);
    before = starts;
    CHECK(kw_digest_sum(DEV, block, 256, &sum) == KW_OK && sum == expected(block, 256, 1000));
    CHECK(starts == before + 1);                    /* an aligned block goes to the unit as it is
                                                     * 정렬된 블록은 그대로 장치에 전달한다. */
    CHECK(kw_digest_set_seed(DEV, 0) == KW_OK);
    CHECK(check_image(block, 100, expected(block, 100, 0)) == KW_OK);
    CHECK(check_image(block, 100, 1) == KW_EIO);
    CHECK(kw_digest_sum(DEV, block, 0, &sum) == KW_EINVAL);
    CHECK(kw_drv_irq_missed == 0);
}

static void test_failures(void)
{
    uint32_t sum = 77;

    bus_error = 1;
    CHECK(kw_digest_sum(DEV, block, 64, &sum) == KW_EIO);
    CHECK(sum == 77 && mapped == NULL && status == 0);
    stuck = 1;
    CHECK(kw_digest_sum(DEV, block, 64, &sum) == KW_ETIMEOUT);
    CHECK(running == 0 && mapped == NULL && (ctrl & XD_CTRL_EN) != 0u);     /* stopped, and on again / 멈췄다가 다시 켰다. */
    stuck = 0;
    CHECK(kw_digest_sum(DEV, block, 64, &sum) == KW_OK && sum == expected(block, 64, 0));
    CHECK(violations == 0);
}

static void test_suspend(void)
{
    uint32_t sum, before = starts;

    __atomic_store_n(&device_over, 1, __ATOMIC_SEQ_CST);
    wait_done(1);
    CHECK(take_down() == KW_OK);
    CHECK(clock_on == 0);
    CHECK(kw_digest_sum(DEV, block, 64, &sum) == KW_ENODEV);
    CHECK(kw_digest_set_seed(DEV, 5) == KW_ENODEV);
    CHECK(starts == before);
    clock_fails = 1;
    CHECK(bring_up(DEV->drv->resume) == KW_EIO);
    DEV->drv->remove(DEV);                          /* does not touch a unit without a clock
                                                     * 클록이 없는 장치에는 접근하지 않는다. */
    clock_fails = 0;
    CHECK(clock_on == 0 && violations == 0);
    CHECK(bring_up(DEV->drv->resume) == KW_OK);
    CHECK(clock_on == 1 && maps != 0 && violations == 0);
}

/* Boot, probe and resume: the lines are off and the driver calls its own handler.
 * 부팅, probe, resume에서는 선이 꺼져 있고 드라이버가 자체 핸들러를 호출한다. */
static void test_polled(void)
{
    uint32_t bus, key;
    int r;

    CHECK(kw_dma_map(block, 64, KW_DMA_TO_DEVICE, &bus) == KW_OK);
    kw_drv_wait_prepare(&data.wait, DEV);
    kw_reg_write32(BASE + XD_SUM, 0u);
    kw_reg_write32(BASE + XD_SRC, bus);
    kw_reg_write32(BASE + XD_LEN, 64u);
    kw_reg_write32(BASE + XD_START, 1u);
    r = kw_drv_wait(&data.wait, DEV, polled_isr, 100);
    CHECK(r == KW_OK && data.cause == XD_STATUS_DONE);
    kw_dma_unmap(block, 64, KW_DMA_TO_DEVICE, bus);
    CHECK(kw_reg_read32(BASE + XD_SUM) == expected(block, 64, 0));
    CHECK(xdigest_isr(DEV) == 0);                   /* nothing left to do / 할 일이 남지 않았다. */

    key = kw_irq_lock();
    CHECK(kw_digest_sum(DEV, block, 64, (uint32_t[1]){ 0 }) == KW_ETIMEOUT);   /* polls 100 ms: nothing completes it
         * 100 ms 동안 폴링한다. 완료시키는 것은 없다. */
    kw_irq_unlock(key);
    CHECK(running == 0 && mapped == NULL && violations == 0);
    DEV->drv->remove(DEV);
    CHECK(clock_on == 0 && violations == 0);
}

KW_TESTS_BEGIN
    KW_TEST(test_probe)
    KW_TEST(test_blocking)
    KW_TEST(test_failures)
    KW_TEST(test_suspend)
    KW_TEST(test_polled)
KW_TESTS_END

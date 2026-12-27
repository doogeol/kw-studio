/* Host test of the driver model: driver core, register library, simulated bus, interrupts, waits, DMA mappings, loadable
 * drivers, power management. One host thread, virtual time: every run is the same. It brings the small drivers of the
 * bindings beside it, so it is their source file, too.
 * 드라이버 모델의 호스트 테스트다. 드라이버 코어, 레지스터 라이브러리, 시뮬레이션 버스, 인터럽트, 대기, DMA 매핑, 로드 가능
 * 드라이버와 전원 관리를 시험한다. 호스트 스레드 하나와 가상 시간을 써서 매번 똑같이 실행된다. 같은 폴더의 바인딩에 필요한
 * 작은 드라이버도 제공하므로 드라이버 소스 파일이기도 하다. */
#include <stdio.h>
#include <string.h>
#include <kw/kw.h>
#include <kw/class.h>
#include <kw/dma_map.h>
#include <kw/drv_arch.h>
#include "devicetree_generated.h"
#include <kw/dtcfg/rtcons.h>
#include <kw/dtcfg/rtmod.h>
#include <kw/dtcfg/rtbad.h>
#include <kw/dtcfg/rtline.h>
#include <kw/dtcfg/rttab.h>
#include "busmaster_model.h"
#include "regtest.h"
#include "regtest_model.h"
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- rtcons: built-in driver without hardware; needs another device ---------
 * rtcons는 하드웨어 없이 다른 장치가 필요한 내장 드라이버다. */
static int cons_probed, aon_probed, cons_probe_error;
static int cons_probe(const struct kw_device *dev) { if (dev == &kw_dev_aon) aon_probed++; else cons_probed++; return cons_probe_error; }
const struct kw_driver kw_drv_rtcons = { .probe = cons_probe };

/* ---- rttab: arrays and rows in the configuration ----------------------------
 * rttab은 설정에 배열과 표의 행을 둔다. */
static int tab_probe(const struct kw_device *dev) { (void)dev; return KW_OK; }
const struct kw_driver kw_drv_rttab = { .probe = tab_probe };

/* ---- rtmod: a driver that arrives at run time (as a module would) -----------
 * rtmod는 모듈처럼 실행 중에 로드되는 드라이버다. */
struct rtmod_data { struct kw_drv_wait wait; uint32_t irqs; };
_Static_assert(sizeof(struct rtmod_data) <= KW_DT_DATA_WORDS_RTMOD * sizeof(uintptr_t),
               "rtmod: raise data-words in dts/bindings/test/rtmod.json");
static int rtmod_probes, rtmod_probe_error, rtmod_refuse;
static char pm_log[32];         /* suspend(): lower case, resume(): upper case; a, b, c = dyn0, dyn1, dyn2
                                 * suspend()는 소문자, resume()은 대문자로 표시한다. a, b, c는 각각 dyn0, dyn1, dyn2다. */
static int pm_note(const struct kw_device *dev, char first)
{
    char c[2] = { (char)(first + (dev == &kw_dev_dyn0 ? 0 : dev == &kw_dev_dyn1 ? 1 : 2)), 0 };

    if (strlen(pm_log) < sizeof pm_log - 1u)
        strcat(pm_log, c);
    return KW_OK;
}

static int rtmod_probe(const struct kw_device *dev)
{
    const struct rtmod_cfg *cfg = dev->cfg;

    rtmod_probes++;
    if (rtmod_probe_error)
        return rtmod_probe_error;
    if (kw_reg_read32(cfg->res.base + RT_ID) != RT_ID_VALUE)
        return KW_ENODEV;
    kw_reg_write32(cfg->res.base + RT_STATUS, RT_STATUS_DONE | RT_STATUS_ERR);
    kw_reg_write32(cfg->res.base + RT_CTRL, RT_CTRL_EN | RT_CTRL_IRQ_EN | KW_FIELD_PREP(RT_CTRL_DELAY, 3u));
    return KW_OK;
}
static int rtmod_suspend(const struct kw_device *dev)
{
    (void)pm_note(dev, 'a');
    return rtmod_refuse && dev == &kw_dev_dyn0 ? KW_EBUSY : KW_OK;
}
static int rtmod_resume(const struct kw_device *dev)
{
    (void)pm_note(dev, 'A');
    return rtmod_probe(dev);
}
static void rtmod_remove(const struct kw_device *dev)
{
    const struct rtmod_cfg *cfg = dev->cfg;

    kw_reg_write32(cfg->res.base + RT_CTRL, 0u);
}
static int rtmod_isr(const struct kw_device *dev)
{
    const struct rtmod_cfg *cfg = dev->cfg;
    struct rtmod_data *d = dev->data;
    uint32_t st = kw_reg_read32(cfg->res.base + RT_STATUS) & (RT_STATUS_DONE | RT_STATUS_ERR);

    if (st == 0u)
        return 0;
    kw_reg_write32(cfg->res.base + RT_STATUS, st);
    d->irqs++;
    kw_drv_wake(&d->wait);
    return 1;
}
static int rtmod_run(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us)
{
    const struct rtmod_cfg *cfg = dev->cfg;
    struct rtmod_data *d = dev->data;

    (void)ctrl;
    kw_drv_wait_prepare(&d->wait, dev);
    kw_reg_set32(cfg->res.base + RT_CTRL, RT_CTRL_START);
    return kw_drv_wait(&d->wait, dev, rtmod_isr, timeout_us);
}
static const struct kw_test_ops rtmod_ops = { .run = rtmod_run };       /* without the optional operations
     * 선택 연산이 없는 경우 */
static const struct kw_driver rtmod_drv = {
    .isr = rtmod_isr, .probe = rtmod_probe, .remove = rtmod_remove, .suspend = rtmod_suspend, .resume = rtmod_resume,
    .api = &rtmod_ops,
};

static int probe_with_two_errors(const struct kw_device *dev) { return dev == &kw_dev_dyn0 ? KW_EIO : KW_ETIMEOUT; }

/* ---- rtbad: a broken driver; its handler never finds the cause of the interrupt ----
 * rtbad는 핸들러가 인터럽트 원인을 전혀 찾지 못하는 고장 난 드라이버다. */
static int rtbad_probe(const struct kw_device *dev)
{
    const struct rtbad_cfg *cfg = dev->cfg;

    kw_reg_write32(cfg->res.base + RT_CTRL, RT_CTRL_EN | RT_CTRL_IRQ_EN | KW_FIELD_PREP(RT_CTRL_DELAY, 1u));
    return KW_OK;
}
static int rtbad_suspend(const struct kw_device *dev) { return pm_note(dev, 'a'); }
static int rtbad_resume(const struct kw_device *dev) { return pm_note(dev, 'A'); }
static uint32_t rtbad_isrs;
static int rtbad_isr(const struct kw_device *dev) { (void)dev; rtbad_isrs++; return 0; }
static const struct kw_driver rtbad_drv = {        /* class none: no table / none 클래스에는 표가 없다. */
    .isr = rtbad_isr, .probe = rtbad_probe, .suspend = rtbad_suspend, .resume = rtbad_resume,
};

/* ---- rtline: a device whose interrupt line the interrupt controller does not have ----
 * rtline은 인터럽트 컨트롤러에 없는 선을 쓰는 장치다. */
static const struct kw_driver rtline_drv = { .isr = rtbad_isr, .probe = tab_probe };

/* ---- the simulated world ------------------------------------------------------
 * 시뮬레이션 환경 */
static struct regtest_model m0, m1, m2, m3, m4, m5;
static struct busmaster_model bm;
static const struct kw_sim_region r0 = { KW_DT_RT0_REG_BASE, KW_DT_RT0_REG_SIZE, &regtest_model_ops, &m0, "rt0" };
static const struct kw_sim_region r1 = { KW_DT_RT1_REG_BASE, KW_DT_RT1_REG_SIZE, &regtest_model_ops, &m1, "rt1" };
static const struct kw_sim_region r2 = { KW_DT_RT2_REG_BASE, KW_DT_RT2_REG_SIZE, &regtest_model_ops, &m2, "rt2" };
static const struct kw_sim_region rb = { KW_DT_BM0_REG_BASE, KW_DT_BM0_REG_SIZE, &busmaster_model_ops, &bm, "bm0" };
static const struct kw_sim_region r3 = { KW_DT_DYN0_REG_BASE, KW_DT_DYN0_REG_SIZE, &regtest_model_ops, &m3, "dyn0" };
static const struct kw_sim_region r4 = { KW_DT_DYN1_REG_BASE, KW_DT_DYN1_REG_SIZE, &regtest_model_ops, &m4, "dyn1" };
static const struct kw_sim_region r5 = { KW_DT_DYN2_REG_BASE, KW_DT_DYN2_REG_SIZE, &regtest_model_ops, &m5, "dyn2" };

static void model(struct regtest_model *m, uint32_t line)
{
    struct kw_sim_model_cfg cfg = { .irq = { line } };

    regtest_model_init(m, &kw_sim_host_env, &cfg);
}

/* Power-on state of everything: models, bus, kernel stand-in, device states.
 * 모델, 버스, 커널 대역, 장치 상태를 모두 전원 켠 직후로 되돌린다. */
static void world_reset(void)
{
    struct kw_sim_model_cfg bcfg = { .irq = { KW_DT_BM0_IRQ } };
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof(struct kw_devstate));
    for (i = 0; i < KW_DT_NUM_UNBOUND; i++) {
        kw_unbound[i].dev->api = kw_api_none;
        kw_unbound[i].dev->drv = NULL;
    }
    memset(kw_dev_rt0.data, 0, sizeof(struct regtest_data));
    memset(kw_dev_rt1.data, 0, sizeof(struct regtest_data));
    memset(kw_dev_rt2.data, 0, sizeof(struct regtest_data));
    memset(kw_dev_dyn0.data, 0, KW_DT_DATA_WORDS_RTMOD * sizeof(uintptr_t));
    memset(kw_dev_dyn2.data, 0, KW_DT_DATA_WORDS_RTMOD * sizeof(uintptr_t));
    model(&m0, KW_DT_RT0_IRQ);
    model(&m1, KW_DT_RT1_IRQ);
    model(&m2, KW_DT_RT2_IRQ);
    busmaster_model_init(&bm, &kw_sim_host_env, &bcfg);
    model(&m3, KW_DT_DYN0_IRQ);
    model(&m4, KW_DT_DYN1_IRQ);
    model(&m5, KW_DT_DYN2_IRQ);
    regtest_model_kill(&m1);                        /* rt1: something else answers at that address
                                                     * rt1의 주소에서는 다른 것이 응답한다. */
    CHECK(kw_sim_bus_map(&r0) == KW_OK && kw_sim_bus_map(&r1) == KW_OK && kw_sim_bus_map(&r2) == KW_OK);
    CHECK(kw_sim_bus_map(&rb) == KW_OK);
    CHECK(kw_sim_bus_map(&r3) == KW_OK && kw_sim_bus_map(&r4) == KW_OK && kw_sim_bus_map(&r5) == KW_OK);
    cons_probe_error = 0; rtmod_refuse = 0; pm_log[0] = 0;
    cons_probed = 0; aon_probed = 0; rtmod_probes = 0; rtmod_probe_error = 0; rtbad_isrs = 0;
    kw_drv_irq_missed = 0; kw_irq_spurious = 0;
#if KW_CFG_DRIVER_DEBUG
    kw_dev_unready_calls = 0;
#endif
}

/* Class calls to devices that were not ready since the last look (KW_CFG_DRIVER_DEBUG).
 * 마지막 확인 이후 준비되지 않은 장치에 대한 클래스 호출(KW_CFG_DRIVER_DEBUG) */
static uint32_t unready(void)
{
#if KW_CFG_DRIVER_DEBUG
    uint32_t n = kw_dev_unready_calls;

    kw_dev_unready_calls = 0;
    return n;
#else
    return 0xFFFFFFFFu;
#endif
}
#define UNREADY(n) (unready() == (n) || !KW_CFG_DRIVER_DEBUG)

static struct regtest_data *rt0_data(void) { return kw_dev_rt0.data; }
static uintptr_t rt0_base(void) { return ((const struct regtest_cfg *)kw_dev_rt0.cfg)->res.base; }
static void set_delay(uint32_t d) { KW_REG_FIELD_SET32(rt0_base() + RT_CTRL, RT_CTRL_DELAY, d); }

/* A device that waits for a loadable driver: no driver, and the table whose every entry answers KW_ENODEV.
 * 로드 가능한 드라이버를 기다리는 장치다. 드라이버가 없고 표의 모든 항목은 KW_ENODEV로 응답한다. */
static int waits(const struct kw_device *dev)
{
    uint32_t i, others = 0;

    for (i = 0; i < KW_API_NONE_OPS; i++)
        others += ((const void *const *)dev->api)[i] == NULL;
    return dev->drv == NULL && dev->api == kw_api_none && others == 0u;
}

static int line_is_on(uint32_t line)            /* takes the interrupt, if it is / 해당 인터럽트면 처리한다. */
{
    kw_sim_irq_raise(line);
    return kw_sim_irq_next() == (int)line;
}

/* The test board has hardware without a driver that owns a line (the bus master, "driver": null),
 * so the dispatch asks the hook of the SoC before it masks a line that no device handler served.
 * 테스트 보드에는 드라이버가 없지만 선을 소유한 하드웨어(버스 마스터, "driver": null)가 있다. 따라서 어떤 장치 핸들러도
 * 처리하지 않은 선을 마스킹하기 전에 디스패처가 SoC 훅에 먼저 묻는다. */
static uint32_t soc_irqs;
static uint32_t soc_shares = 0xFFFFFFFFu;       /* a line of a device that hardware of the SoC uses, too
                                                 * SoC 하드웨어도 사용하는 장치의 선 */
int kw_soc_irq(uint32_t line)
{
    if (line == soc_shares) {
        soc_irqs++;
        return 1;
    }
    if (line != KW_DT_BM0_IRQ)
        return 0;                   /* not ours: the core masks and counts it / 우리 선이 아니므로 코어가 마스킹하고 센다. */
    kw_reg_write32(KW_DT_BM0_REG_BASE + BM_STATUS, kw_reg_read32(KW_DT_BM0_REG_BASE + BM_STATUS));
    soc_irqs++;
    return 1;
}

/* ---- 1: the whole life of the devices ------------------------------------------
 * 1단계는 장치의 전체 수명 주기다. */
static void test_life(void)
{
    static const struct kw_sim_region overlap = { 0x1010u, 0x20u, &regtest_model_ops, &m0, "x" };
    static const struct kw_sim_region in_dma_window = { 0x80000000u, 0x20u, &regtest_model_ops, &m0, "y" };
    static KW_DMA_BUF(buf, 64);
    static struct kw_driver broken;
    static struct kw_test_ops no_run;
    uint32_t words[2] = { 0x11223344u, 0xAABBCCDDu }, back[2] = { 0, 0 }, i, sum = 0, isrs;
    uint64_t t0;
    uint32_t bus = 0;

    world_reset();
    CHECK(kw_sim_bus_map(&overlap) == KW_EEXIST && kw_sim_bus_map(&in_dma_window) == KW_EEXIST);

    /* boot context: only the early device is probed; a wait polls; no handler runs
     * 부팅 중에는 조기 초기화 장치만 probe한다. 대기는 폴링하며 핸들러는 실행되지 않는다. */
    CHECK(kw_dev_init(0) == 0 && kw_dev_is_ready(&kw_dev_rt0) && kw_dev_state(&kw_dev_rt1) == KW_DEV_UNBOUND);
    CHECK(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK && rt0_data()->irqs == 1 && kw_stub_isr_count() == 0);
    CHECK(kw_sim_time_us() >= 300 && kw_sim_time_us() < 400);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0);                     /* rt1 is "not there": not a failure / rt1은 "미장착"으로 실패가 아니다. */
    CHECK(kw_dev_state(&kw_dev_rt1) == KW_DEV_FAILED && kw_dev_error(&kw_dev_rt1) == KW_ENODEV);
    CHECK(kw_dev_state(&kw_dev_cons) == KW_DEV_FAILED && kw_dev_error(&kw_dev_cons) == KW_ENODEV && cons_probed == 0);
    CHECK(kw_dev_is_ready(&kw_dev_rt2) && kw_dev_is_ready(&kw_dev_aon) && aon_probed == 1 && kw_dev_is_ready(&kw_dev_tab0));
    CHECK(kw_dev_state(&kw_dev_dyn0) == KW_DEV_UNBOUND && kw_dev_dyn0.drv == NULL);
    CHECK(kw_dev_init(1) == 0 && kw_sim_violations == 0);
    CHECK(cons_probed == 0 && aon_probed == 1);     /* nothing again in a second round
                                                     * 두 번째 반복에서도 아무것도 하지 않는다. */
    /* a built-in device has the table of its driver from the start, and keeps it when its probe fails; class none has none
     * 내장 장치는 처음부터 드라이버 표가 있고 probe가 실패해도 유지한다. none 클래스에는 표가 없다. */
    CHECK(kw_dev_rt0.api == &regtest_api && kw_dev_rt1.api == &regtest_api && kw_dev_rt1.drv == &kw_drv_regtest);
    CHECK(kw_dev_aon.api == NULL && kw_dev_aon.drv == &kw_drv_rtcons);
    CHECK(kw_test_run(&kw_dev_rt1, 0, 1000) == KW_ENODEV && UNREADY(1));    /* absent: the driver says so (rule 6)
         * 장치가 없다고 드라이버가 알린다(규칙 6). */
    /* a device that waits for its driver refuses every class call, the optional ones, too
     * 드라이버를 기다리는 장치는 선택 연산까지 모든 클래스 호출을 거부한다. */
    CHECK(waits(&kw_dev_dyn0) && waits(&kw_dev_dyn1) && waits(&kw_dev_dyn2) && waits(&kw_dev_dyn3));
    CHECK(kw_test_run(&kw_dev_dyn0, 0, 1000) == KW_ENODEV && kw_test_put(&kw_dev_dyn0, words, 2) == KW_ENODEV && UNREADY(2));

    /* names
     * 이름 */
    CHECK(kw_dev_find("rt0") == &kw_dev_rt0 && kw_dev_find("rt") == NULL && kw_dev_find("rt00") == NULL);
    CHECK(kw_dev_find_class("rt0", KW_CLASS_TEST) == &kw_dev_rt0 && kw_dev_find_class("rt0", KW_CLASS_SERIAL) == NULL);
    CHECK(KW_DT_CONSOLE == &kw_dev_rt0 && KW_DT_ALIAS_DYN0 == &kw_dev_dyn0);

    /* more operations of the class: optional, and refused by a device that is not ready
     * 클래스의 추가 연산은 선택 사항이며 준비되지 않은 장치는 거부한다. */
    CHECK(kw_test_put(&kw_dev_rt0, words, 2) == KW_OK && kw_test_get(&kw_dev_rt0, back, 2) == KW_OK && memcmp(words, back, 8) == 0);
    CHECK(kw_test_get(&kw_dev_rt1, back, 2) == KW_ENODEV && UNREADY(1) && UNREADY(0));

    /* references
     * 참조 */
    CHECK(kw_dev_get(&kw_dev_rt0) == KW_OK && kw_dev_rt0.state->refs == 1);
    kw_dev_put(&kw_dev_rt0);
    CHECK(kw_dev_rt0.state->refs == 0 && kw_dev_get(&kw_dev_rt1) == KW_ENODEV && kw_dev_rt1.state->refs == 0);
    CHECK(kw_dev_get(&kw_dev_dyn0) == KW_ENODEV && kw_dev_dyn0.state->refs == 0);      /* it waits for its driver
         * 드라이버를 기다린다. */

    /* a class call that blocks until the interrupt handler wakes it; time passes in ticks
     * 인터럽트 핸들러가 깨울 때까지 블록되는 클래스 호출이다. 시간은 틱 단위로 흐른다. */
    t0 = kw_sim_time_us();
    isrs = kw_stub_isr_count();
    CHECK(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK && rt0_data()->irqs == 2 && kw_stub_isr_count() == isrs + 1);
    CHECK(kw_sim_time_us() - t0 == 1000 && kw_drv_irq_missed == 0);
    /* time-out: the driver stops the operation, so nothing arrives late
     * 시간 초과 시 드라이버가 작업을 멈추므로 뒤늦게 오는 것이 없다. */
    set_delay(50);
    t0 = kw_sim_time_us();
    CHECK(kw_test_run(&kw_dev_rt0, 0, 1000) == KW_ETIMEOUT && kw_sim_time_us() - t0 >= 1000);
    kw_sim_time_advance(10000);
    CHECK(rt0_data()->irqs == 2 && regtest_model_reg(&m0, RT_STATUS) == 0 && kw_sim_irq_level(KW_DT_RT0_IRQ) == 0);
    set_delay(3);
    /* the interrupt line is masked behind the driver's back: the wait still ends correctly
     * 드라이버 모르게 인터럽트 선을 마스킹해도 대기가 올바르게 끝난다. */
    kw_arch_irq_disable(KW_DT_RT0_IRQ);
    CHECK(kw_test_run(&kw_dev_rt0, 0, 5000) == KW_OK && kw_drv_irq_missed == 1);
    CHECK(kw_arch_irq_enable(KW_DT_RT0_IRQ, 1) == KW_OK);
    CHECK(kw_test_run(&kw_dev_rt0, 0, 5000) == KW_OK && kw_drv_irq_missed == 1 && kw_sim_violations == 0);

    /* DMA: the device writes memory the driver mapped; the CPU sees nothing before unmap
     * DMA에서 장치가 드라이버가 매핑한 메모리에 쓴다. 매핑 해제 전에는 CPU에 보이지 않는다. */
    CHECK(kw_dma_map(buf + 1, 64, KW_DMA_FROM_DEVICE, &bus) == KW_EINVAL && kw_dma_map(buf, 0, KW_DMA_FROM_DEVICE, &bus) == KW_EINVAL);
    CHECK(kw_sim_violations == 0 && kw_sim_dma_live() == 0);    /* an ordinary answer: the driver takes its bounce buffer
                                                                 * 일반적인 응답이다. 드라이버가 바운스 버퍼를 사용한다. */
    memset(buf, 0, 64);
    CHECK(kw_dma_map(buf, 64, KW_DMA_FROM_DEVICE, &bus) == KW_OK && (bus & (KW_DMA_ALIGN - 1u)) == 0 && kw_sim_dma_live() == 1);
    kw_reg_write32(rt0_base() + RT_DMA_ADDR, bus);
    CHECK(kw_test_run(&kw_dev_rt0, RT_CTRL_DMA_RX, 10000) == KW_OK);
    CHECK(buf[0] == 0xDD && buf[63] == 0xDD);       /* reading before unmap shows poison, as a stale cache would
                                                     * 매핑 해제 전에 읽으면 오래된 캐시처럼 오염 표시값이 보인다. */
    kw_dma_unmap(buf, 64, KW_DMA_FROM_DEVICE, bus);
    CHECK(buf[0] == 0x40 && buf[63] == 0x7F && kw_sim_violations == 0 && kw_sim_dma_live() == 0);
    for (i = 0; i < 64; i++) {
        buf[i] = (uint8_t)i;
        sum += i;
    }
    CHECK(kw_dma_map(buf, 64, KW_DMA_TO_DEVICE, &bus) == KW_OK);
    buf[0] = 99;                                    /* too late: the device sees the content at map time
                                                     * 너무 늦었다. 장치에는 매핑할 때의 내용이 보인다. */
    kw_reg_write32(rt0_base() + RT_DMA_ADDR, bus);
    CHECK(kw_test_run(&kw_dev_rt0, RT_CTRL_DMA_TX, 10000) == KW_OK && kw_reg_read32(rt0_base() + RT_SUM) == sum);
    CHECK(kw_test_run(&kw_dev_rt0, RT_CTRL_DMA_RX, 10000) == KW_EIO);   /* wrong direction / 잘못된 방향 */
    CHECK(kw_sim_violations == 1 && kw_reg_read32(rt0_base() + RT_STATUS) == 0);
    kw_dma_unmap(buf, 64, KW_DMA_TO_DEVICE, bus);
    CHECK(kw_test_run(&kw_dev_rt0, RT_CTRL_DMA_TX, 10000) == KW_EIO);   /* use after unmap / 매핑 해제 후 사용 */
    CHECK(kw_sim_violations == 2);
    kw_dma_unmap(buf, 64, KW_DMA_TO_DEVICE, bus);                       /* unmapped twice / 매핑을 두 번 해제했다. */
    CHECK(kw_sim_violations == 3);
    kw_sim_violations = 0;

    /* access checks of the bus, and the model's own checks. A class call to a ready device is not counted.
     * 버스의 접근 검사와 모델 자체 검사를 확인한다. 준비된 장치의 클래스 호출은 세지 않는다. */
    CHECK(UNREADY(0));
    CHECK(kw_reg_read16(rt0_base() + RT_CFG16 + 1) == 0xFFFF && kw_sim_violations == 1);    /* misaligned / 정렬이 맞지 않는다. */
    CHECK(kw_reg_read32(rt0_base() + 0x1E) == 0xFFFFFFFFu && kw_sim_violations == 2);       /* misaligned, across the end of the region
         * 정렬이 맞지 않고 영역 끝을 넘는다. */
    CHECK(kw_reg_read32(0x9000u) == 0xFFFFFFFFu && kw_sim_violations == 3);                 /* nothing there
         * 그곳에 아무것도 없다. */
    kw_reg_write32(rt0_base() + RT_ID, 0);                                                  /* read-only register
         * 읽기 전용 레지스터 */
    CHECK(kw_sim_violations == 4 && strstr(kw_sim_last_violation(), "read-only register") != NULL);
    /* the register file of the model: what the table of a model catches by itself
     * 모델의 레지스터 집합에서 표만으로 검출하는 항목 */
    CHECK(kw_reg_read8(rt0_base() + 0x1C) == 0xFF && kw_sim_violations == 5);               /* no register at this offset
         * 이 오프셋에는 레지스터가 없다. */
    CHECK(kw_reg_read16(rt0_base() + RT_CTRL) == 0xFFFF && kw_sim_violations == 6);         /* a 32-bit register read with 16 bits
         * 32비트 레지스터를 16비트로 읽는다. */
    kw_reg_write8(rt0_base() + RT_CFG16, 1);                                                /* a 16-bit register written with 8 bits
         * 16비트 레지스터에 8비트로 쓴다. */
    CHECK(kw_sim_violations == 7 && kw_reg_read16(rt0_base() + RT_CFG16) == 0);
    kw_reg_set32(rt0_base() + RT_CTRL, KW_BIT(31));                                         /* a reserved bit / 예약된 비트 */
    CHECK(kw_sim_violations == 8 && strstr(kw_sim_last_violation(), "reserved bit") != NULL);
    CHECK((kw_reg_read32(rt0_base() + RT_CTRL) & KW_BIT(31)) == 0u);                        /* and it did not stick
         * 쓴 값도 유지되지 않았다. */
    kw_sim_violations = 4;
    kw_reg_write16(rt0_base() + RT_CFG16, 0xBEEF);
    kw_reg_write8(rt0_base() + RT_CFG8, 0x5A);
    CHECK(kw_reg_read16(rt0_base() + RT_CFG16) == 0xBEEF && kw_reg_read8(rt0_base() + RT_CFG8) == 0x5A);
    kw_reg_update16(rt0_base() + RT_CFG16, 0x00F0, 0x0050);
    kw_reg_update16(rt0_base() + RT_CFG16, 0x00F0, 0xFF5F);                                 /* bits of the value outside the mask
         * 마스크 밖에 있는 값의 비트 */
    CHECK(kw_reg_read16(rt0_base() + RT_CFG16) == 0xBE5F);
    kw_reg_write32(rt0_base() + RT_DMA_ADDR, 0x12345678u);
    kw_reg_update32(rt0_base() + RT_DMA_ADDR, 0x0000FF00u, 0xFFFFABFFu);
    CHECK(kw_reg_read32(rt0_base() + RT_DMA_ADDR) == 0x1234AB78u);
    kw_reg_write32(rt0_base() + RT_DMA_ADDR, 0);
    kw_reg_update8(rt0_base() + RT_CFG8, 0x0F, 0xF3);
    CHECK(kw_reg_read8(rt0_base() + RT_CFG8) == 0x53);
    kw_reg_update8(rt0_base() + RT_CFG8, 0x0F, 0x0A);
    kw_reg_set8(rt0_base() + RT_CFG8, 0x80);
    kw_reg_clear8(rt0_base() + RT_CFG8, 0x02);
    CHECK(kw_reg_read16(rt0_base() + RT_CFG16) == 0xBE5F && kw_reg_read8(rt0_base() + RT_CFG8) == 0xD8);
    CHECK(kw_reg_poll8(rt0_base() + RT_BUSY8, 1, 0, 0) == KW_OK && kw_reg_poll16(rt0_base() + RT_CFG16, 0xF, 0xE, 20) == KW_ETIMEOUT);
    CHECK(m0.starts == 9);
    CHECK(KW_FIELD_GET(RT_CTRL_DELAY, 0x1234u) == 0x12 && KW_FIELD_PREP(RT_CTRL_DELAY, 0x1FFu) == 0xFF00u &&
          KW_FIELD_MAX(RT_CTRL_DELAY) == 255 && KW_FIELD_FIT(RT_CTRL_DELAY, 255) && !KW_FIELD_FIT(RT_CTRL_DELAY, 256) &&
          KW_MASK(31, 0) == 0xFFFFFFFFu && KW_MASK(0, 0) == 1u && KW_MASK(31, 31) == 0x80000000u);
    CHECK(kw_sim_violations == 4);
    kw_sim_violations = 0;

    /* loadable drivers: checks at the door
     * 로드 가능 드라이버의 진입 검사 */
    CHECK(kw_driver_register(NULL, KW_DT_COMPAT_RTMOD) == KW_EINVAL);
    broken = rtmod_drv;
    broken.probe = NULL;
    CHECK(kw_driver_register(&broken, KW_DT_COMPAT_RTMOD) == KW_EINVAL);            /* no init function of a device
         * 장치의 초기화 함수가 없다. */
    broken = rtmod_drv;
    broken.api = NULL;
    CHECK(kw_driver_register(&broken, KW_DT_COMPAT_RTMOD) == KW_EINVAL && rtmod_probes == 0);   /* no table / 표가 없다. */
    broken.api = &no_run;
    CHECK(kw_driver_register(&broken, KW_DT_COMPAT_RTMOD) == KW_EINVAL && rtmod_probes == 0);   /* class operation missing
         * 클래스 연산이 빠졌다. */
    broken = rtmod_drv;
    broken.isr = NULL;
    CHECK(kw_driver_register(&broken, KW_DT_COMPAT_RTMOD) == KW_EINVAL && rtmod_probes == 0);   /* the device has a line
         * 장치가 선을 갖고 있다. */
    CHECK(waits(&kw_dev_dyn0) && waits(&kw_dev_dyn2) && kw_dev_state(&kw_dev_dyn0) == KW_DEV_UNBOUND);
    CHECK(kw_driver_register(&rtmod_drv, 0x12345678u) == KW_ENODEV && rtmod_probes == 0);       /* other binding version
         * 다른 바인딩 버전 */
    CHECK(kw_driver_register(&rtbad_drv, KW_DT_COMPAT_RTBAD) == KW_ENODEV && kw_dev_dyn1.drv == NULL);  /* its provider is not ready
         * 공급 장치가 준비되지 않았다. */
    rtmod_probe_error = KW_EIO;
    CHECK(kw_driver_register(&rtmod_drv, KW_DT_COMPAT_RTMOD) == KW_EIO && rtmod_probes == 2);   /* both devices were tried
         * 두 장치를 모두 시도했다. */
    CHECK(kw_dev_state(&kw_dev_dyn0) == KW_DEV_FAILED && kw_dev_error(&kw_dev_dyn0) == KW_EIO && kw_dev_dyn0.drv == NULL);
    /* the driver is freed next: nothing leads to its table any more
     * 곧 드라이버를 해제하므로 더는 그 표에 이르는 경로가 없다. */
    CHECK(waits(&kw_dev_dyn0) && waits(&kw_dev_dyn2) && kw_test_run(&kw_dev_dyn0, 0, 1000) == KW_ENODEV && UNREADY(1));
    rtmod_probe_error = 0;
    broken = rtmod_drv;
    broken.probe = probe_with_two_errors;
    CHECK(kw_driver_register(&broken, KW_DT_COMPAT_RTMOD) == KW_EIO);               /* the first error, not the last one
         * 마지막 오류 대신 첫 오류를 쓴다. */
    CHECK(kw_dev_error(&kw_dev_dyn0) == KW_EIO && kw_dev_error(&kw_dev_dyn2) == KW_ETIMEOUT);
    /* bind, use, busy rules, unbind
     * 연결, 사용, 사용 중 규칙, 연결 해제 */
    CHECK(kw_test_driver_register(&rtmod_drv, KW_DT_COMPAT_RTMOD) == KW_OK && kw_dev_is_ready(&kw_dev_dyn0) && kw_dev_dyn0.drv == &rtmod_drv);
    CHECK(kw_dev_is_ready(&kw_dev_dyn2) && (kw_dev_dyn0.state->flags & KW_DEV_F_IRQ));          /* both devices; the core switched the lines on
         * 두 장치 모두 코어가 선을 켰다. */
    CHECK(kw_dev_dyn0.api == &rtmod_ops && kw_dev_dyn2.api == &rtmod_ops && kw_test_put(&kw_dev_dyn0, words, 2) == KW_ENOTSUP);
    CHECK(kw_driver_register(&rtmod_drv, KW_DT_COMPAT_RTMOD) == KW_EEXIST && rtmod_probes == 4);
    CHECK(kw_driver_register(&broken, KW_DT_COMPAT_RTMOD) == KW_ENODEV);            /* bound to another driver: this one serves nothing
         * 다른 드라이버에 연결되어 이 드라이버가 담당하는 장치는 없다. */
    CHECK(kw_test_run(&kw_dev_dyn0, 0, 10000) == KW_OK && ((struct rtmod_data *)kw_dev_dyn0.data)->irqs == 1);
    CHECK(kw_dev_get(&kw_dev_dyn0) == KW_OK && kw_driver_unregister(&rtmod_drv) == KW_EBUSY && kw_dev_is_ready(&kw_dev_dyn0));
    kw_dev_put(&kw_dev_dyn0);
    CHECK(kw_driver_register(&rtbad_drv, KW_DT_COMPAT_RTBAD) == KW_OK);             /* dyn1 needs dyn0
         * dyn1에는 dyn0이 필요하다. */
    CHECK(kw_driver_unregister(&rtmod_drv) == KW_EBUSY && kw_dev_is_ready(&kw_dev_dyn0));   /* a bound device needs it
         * 연결된 장치가 필요로 한다. */
    /* interrupt storm: the core finds the handler that serves nothing and shuts its line; nothing hangs
     * 인터럽트 폭주 시 코어가 아무것도 처리하지 않는 핸들러를 찾아 선을 차단한다. 멈추는 곳은 없다. */
    kw_reg_set32(KW_DT_DYN1_REG_BASE + RT_CTRL, RT_CTRL_START);
    kw_sim_time_advance(1000);
    CHECK(rtbad_isrs == KW_IRQ_IDLE_LIMIT && kw_irq_spurious == 1 && kw_irq_spurious_line == KW_DT_DYN1_IRQ);
    CHECK(kw_sim_violations == 0 && kw_sim_irq_level(KW_DT_DYN1_IRQ) == 1);
    kw_irq_spurious = 0;
    CHECK(kw_driver_unregister(&rtbad_drv) == KW_OK && kw_dev_dyn1.drv == NULL);
    CHECK(kw_driver_unregister(&rtmod_drv) == KW_OK && kw_dev_dyn0.drv == NULL && waits(&kw_dev_dyn2));
    CHECK(waits(&kw_dev_dyn0) && UNREADY(0) && kw_test_run(&kw_dev_dyn0, 0, 1000) == KW_ENODEV && UNREADY(1));
    CHECK(kw_dev_state(&kw_dev_dyn0) == KW_DEV_UNBOUND && regtest_model_reg(&m3, RT_CTRL) == 0 && kw_driver_unregister(&rtmod_drv) == KW_ENODEV);
    CHECK(kw_driver_unregister(&kw_drv_regtest) == KW_ENODEV);                      /* a built-in driver cannot be removed
         * 내장 드라이버는 제거할 수 없다. */
    CHECK(kw_sim_irq_level(KW_DT_DYN1_IRQ) == 1);                                   /* still asserted, but nobody listens
         * 신호는 남아 있지만 아무도 받지 않는다. */
    CHECK(!line_is_on(KW_DT_DYN0_IRQ));                                             /* a device without a driver: its line is off
         * 드라이버가 없는 장치는 선이 꺼져 있다. */
    kw_irq_dispatch(KW_DT_BM0_IRQ);                                                 /* a line of hardware without a driver: the SoC hook
         * 드라이버 없는 하드웨어의 선은 SoC 훅이 처리한다. */
    kw_irq_dispatch(200);                                                           /* a line beyond the table
         * 표 범위를 넘는 선 */
    CHECK(kw_irq_spurious == 1 && kw_irq_spurious_line == 200 && soc_irqs == 1);
    CHECK(kw_arch_irq_enable(64, 0) == KW_EINVAL);                                  /* the controller has 64 lines
         * 컨트롤러에는 선이 64개 있다. */
    /* an interrupt line the controller does not have: the device fails with the controller's error
     * 컨트롤러에 없는 인터럽트 선을 쓰면 장치가 컨트롤러 오류로 실패한다. */
    CHECK(kw_driver_register(&rtline_drv, KW_DT_COMPAT_RTLINE) == KW_EINVAL && kw_dev_dyn3.drv == NULL);
    CHECK(kw_dev_state(&kw_dev_dyn3) == KW_DEV_FAILED && kw_dev_error(&kw_dev_dyn3) == KW_EINVAL && kw_dev_dyn3.state->flags == 0);
    /* a driver with two devices: one is missing now and is bound by a later register
     * 장치가 두 개인 드라이버다. 지금 없는 장치 하나는 나중에 등록할 때 연결된다. */
    regtest_model_kill(&m5);
    CHECK(kw_driver_register(&rtmod_drv, KW_DT_COMPAT_RTMOD) == KW_OK && rtmod_probes == 6);
    CHECK(kw_dev_is_ready(&kw_dev_dyn0) && kw_dev_state(&kw_dev_dyn2) == KW_DEV_FAILED && kw_dev_dyn2.drv == NULL);
    CHECK(kw_dev_error(&kw_dev_dyn2) == KW_ENODEV);
    CHECK(waits(&kw_dev_dyn2) && kw_dev_dyn0.api == &rtmod_ops);
    model(&m5, KW_DT_DYN2_IRQ);                                                     /* the hardware is there after all
         * 결국 하드웨어는 존재한다. */
    CHECK(kw_driver_register(&rtmod_drv, KW_DT_COMPAT_RTMOD) == KW_OK && rtmod_probes == 7 && kw_dev_is_ready(&kw_dev_dyn2));
    CHECK(kw_driver_register(&rtmod_drv, KW_DT_COMPAT_RTMOD) == KW_EEXIST && rtmod_probes == 7);
    CHECK(kw_test_run(&kw_dev_dyn2, 0, 10000) == KW_OK && ((struct rtmod_data *)kw_dev_dyn2.data)->irqs == 1);

    /* suspend and resume
     * 중단과 재개 */
    CHECK(kw_dev_get(&kw_dev_rt0) == KW_OK);                                        /* held over the whole round
         * 한 회차 내내 유지한다. */
    set_delay(50);
    kw_reg_update32(rt0_base() + RT_CTRL, RT_CTRL_START | RT_CTRL_DMA_RX | RT_CTRL_DMA_TX, RT_CTRL_START);
    CHECK(kw_pm_suspend() == KW_EBUSY && kw_dev_is_ready(&kw_dev_rt0) && kw_dev_is_ready(&kw_dev_dyn0));    /* undone
         * 되돌렸다. */
    CHECK(kw_test_run(&kw_dev_dyn0, 0, 10000) == KW_OK);                            /* dyn0 works again after the undo
         * 되돌린 뒤 dyn0이 다시 동작한다. */
    kw_sim_time_advance(6000);
    CHECK(kw_pm_suspend() == KW_OK && kw_dev_state(&kw_dev_rt0) == KW_DEV_SUSPENDED && kw_dev_state(&kw_dev_dyn0) == KW_DEV_SUSPENDED);
    CHECK(kw_dev_state(&kw_dev_rt1) == KW_DEV_FAILED && !(kw_dev_rt0.state->flags & KW_DEV_F_IRQ));
    /* always on: "aon" by its property, rt2 because aon needs it. It works through its interrupt meanwhile.
     * "aon"은 속성 때문에, rt2는 aon에 필요해서 항상 켜져 있다. 그동안에도 인터럽트로 동작한다. */
    CHECK(kw_dev_is_ready(&kw_dev_aon) && kw_dev_is_ready(&kw_dev_rt2) && kw_test_run(&kw_dev_rt2, 0, 10000) == KW_OK && UNREADY(0));
    CHECK(kw_test_get(&kw_dev_rt0, back, 2) == KW_ENODEV && UNREADY(1) && kw_dev_get(&kw_dev_rt0) == KW_ENODEV);
    CHECK(kw_test_run(&kw_dev_rt0, 0, 1000) == KW_ENODEV && UNREADY(1) && kw_driver_unregister(&rtmod_drv) == KW_EBUSY);
    CHECK(kw_driver_unregister_range(&rtmod_drv, &rtmod_drv + 1) == KW_EBUSY);                  /* suspended: not now
         * 중단 중이므로 지금은 안 된다. */
    CHECK(kw_pm_suspend() == KW_OK);                                                /* nothing left to do
         * 할 일이 남지 않았다. */
    CHECK(kw_pm_resume() == 0 && kw_dev_is_ready(&kw_dev_rt0) && kw_dev_is_ready(&kw_dev_dyn0));
    set_delay(3);
    CHECK(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK && kw_test_run(&kw_dev_dyn0, 0, 10000) == KW_OK);
    CHECK(kw_test_put(&kw_dev_rt0, words, 1) == KW_OK && kw_test_get(&kw_dev_rt0, back, 1) == KW_OK && kw_dev_rt0.state->refs == 1);
    kw_dev_put(&kw_dev_rt0);                                                        /* the reference has survived
         * 참조가 유지되었다. */
    /* a provider that does not come back takes its consumer down with it
     * 공급 장치가 복귀하지 못하면 사용하는 장치도 함께 실패한다. */
    model(&m4, KW_DT_DYN1_IRQ);                                                     /* power cycle: its old interrupt cause is gone
         * 전원을 껐다 켜면 이전 인터럽트 원인이 사라진다. */
    CHECK(kw_driver_register(&rtbad_drv, KW_DT_COMPAT_RTBAD) == KW_OK && kw_pm_suspend() == KW_OK);
    regtest_model_kill(&m3);
    CHECK(kw_pm_resume() == 2 && kw_dev_state(&kw_dev_dyn0) == KW_DEV_FAILED && kw_dev_state(&kw_dev_dyn1) == KW_DEV_FAILED);
    CHECK(kw_dev_error(&kw_dev_dyn0) == KW_ENODEV && kw_dev_is_ready(&kw_dev_rt0) && kw_dev_is_ready(&kw_dev_dyn2));
    /* unloading after that: the consumer first (a failed device is removed like a ready one), then the provider
     * 이후에는 사용하는 장치를 먼저 내리고 공급 장치를 내린다. 실패한 장치도 준비된 장치와 똑같이 제거한다. */
    CHECK(kw_driver_unregister(&rtmod_drv) == KW_EBUSY);                            /* dyn1 is still bound to rtbad and needs dyn0
         * dyn1은 아직 rtbad와 연결되어 있고 dyn0이 필요하다. */
    CHECK(kw_driver_unregister_range(&rtmod_drv, &rtmod_drv + 1) == KW_EBUSY && kw_dev_dyn0.drv == &rtmod_drv);
    CHECK(kw_driver_unregister(&rtbad_drv) == KW_OK && kw_dev_state(&kw_dev_dyn1) == KW_DEV_UNBOUND);
    CHECK(kw_driver_unregister(&rtmod_drv) == KW_OK && waits(&kw_dev_dyn0) && waits(&kw_dev_dyn2));
    CHECK(kw_dev_state(&kw_dev_dyn0) == KW_DEV_UNBOUND && kw_dev_state(&kw_dev_dyn2) == KW_DEV_UNBOUND && regtest_model_reg(&m5, RT_CTRL) == 0);
    CHECK(kw_sim_violations == 0 && kw_sim_dma_live() == 0);
    if (kw_sim_violations)
        printf("violation: %s\n", kw_sim_last_violation());
}

/* ---- 1b: a module goes: every driver object of an address range ---------------------
 * 1b에서 모듈이 내려가면 주소 범위의 모든 드라이버 객체를 처리한다. */
static struct { struct kw_driver bad, mod; } image;     /* two drivers of one "module" / 한 "모듈"의 드라이버 두 개 */

static void range_remove(const struct kw_device *dev)
{
    (void)pm_note(dev, 'a');
    if (dev != &kw_dev_dyn1)
        rtmod_remove(dev);
    else {
        CHECK(kw_dev_dyn0.drv == &image.mod);   /* what it needs is still bound / 필요한 장치가 아직 연결되어 있다. */
        CHECK(kw_dev_dyn0.api == &rtmod_ops);
    }
}

static void test_range(void)
{
    const void *lo = &image, *hi = &image + 1;
    char order[4] = "";
    uint32_t i, n = 0;

    world_reset();
    image.bad = rtbad_drv;
    image.mod = rtmod_drv;
    image.bad.remove = image.mod.remove = range_remove;
    for (i = KW_DT_NUM_DEVICES; i-- > 0u && n < 3u; )   /* the reverse of the probe order / probe 순서의 역순 */
        if (kw_devices[i] == &kw_dev_dyn0 || kw_devices[i] == &kw_dev_dyn1 || kw_devices[i] == &kw_dev_dyn2)
            order[n++] = (char)(kw_devices[i] == &kw_dev_dyn0 ? 'a' : kw_devices[i] == &kw_dev_dyn1 ? 'b' : 'c');
    (void)kw_dev_init(0);
    kw_stub_start();
    (void)kw_dev_init(1);
    CHECK(kw_driver_unregister_range(lo, hi) == KW_OK);                 /* nothing is bound to the range
         * 범위에 연결된 것이 없다. */
    CHECK(kw_driver_register(&image.mod, KW_DT_COMPAT_RTMOD) == KW_OK && kw_driver_register(&image.bad, KW_DT_COMPAT_RTBAD) == KW_OK);
    /* refused while a device is referenced: nothing changes, also not for the devices that are free
     * 장치에 참조가 있으면 거부한다. 비어 있는 장치까지 아무것도 바뀌지 않는다. */
    CHECK(kw_dev_get(&kw_dev_dyn2) == KW_OK && kw_driver_unregister_range(lo, hi) == KW_EBUSY);
    CHECK(kw_dev_is_ready(&kw_dev_dyn0) && kw_dev_is_ready(&kw_dev_dyn1) && kw_dev_is_ready(&kw_dev_dyn2) && pm_log[0] == 0);
    CHECK(kw_test_run(&kw_dev_dyn2, 0, 10000) == KW_OK && kw_test_run(&kw_dev_dyn0, 0, 10000) == KW_OK);
    kw_dev_put(&kw_dev_dyn2);
    /* a range that covers only the provider is refused, because dyn1 (another driver) needs dyn0
     * 다른 드라이버의 dyn1에 dyn0이 필요하므로 공급 장치만 포함하는 범위는 거부한다. */
    CHECK(kw_driver_unregister_range(&image.mod, hi) == KW_EBUSY && kw_dev_dyn0.drv == &image.mod);
    /* consumer and provider in one range: the consumer goes first
     * 사용하는 장치와 공급 장치가 한 범위에 있으면 사용하는 쪽부터 제거한다. */
    CHECK(kw_driver_unregister_range(lo, hi) == KW_OK && waits(&kw_dev_dyn0) && waits(&kw_dev_dyn1) && waits(&kw_dev_dyn2));
    CHECK(n == 3 && strcmp(pm_log, order) == 0 && strchr(pm_log, 'b') < strchr(pm_log, 'a'));
    CHECK(kw_dev_dyn0.drv == NULL && kw_dev_dyn1.drv == NULL && kw_dev_dyn2.drv == NULL && kw_dev_state(&kw_dev_dyn1) == KW_DEV_UNBOUND);
    CHECK(regtest_model_reg(&m3, RT_CTRL) == 0 && regtest_model_reg(&m5, RT_CTRL) == 0 && kw_dev_dyn0.state->flags == 0);
    CHECK(kw_driver_unregister(&image.mod) == KW_ENODEV);               /* what the module's own exit() then sees
         * 그 뒤 모듈 자체의 exit()가 보는 상태 */
    CHECK(kw_driver_register(&image.mod, KW_DT_COMPAT_RTMOD) == KW_OK && kw_driver_unregister_range(lo, hi) == KW_OK && waits(&kw_dev_dyn0));
    CHECK(kw_sim_violations == 0);
}

/* ---- 1b2: errors of drivers at boot, reference limit, order of suspend and resume --------
 * 1b2는 부팅 시 드라이버 오류, 참조 한도, 중단과 재개의 순서를 확인한다. */
static void test_errors(void)
{
    uint32_t i, ok = 0;

    /* probe() of a built-in device fails with something else than KW_ENODEV: a failure, the others go on
     * 내장 장치의 probe()가 KW_ENODEV 외의 오류로 실패하면 실패로 기록하고 나머지는 계속 진행한다. */
    world_reset();
    cons_probe_error = KW_EIO;
    (void)kw_dev_init(0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 1 && aon_probed == 1 && kw_dev_state(&kw_dev_aon) == KW_DEV_FAILED && kw_dev_error(&kw_dev_aon) == KW_EIO);
    CHECK(kw_dev_is_ready(&kw_dev_tab0) && kw_dev_get(&kw_dev_aon) == KW_ENODEV);
    /* 255 references; the next one is refused and changes nothing
     * 참조가 255개면 다음 요청은 거부되고 아무것도 바뀌지 않는다. */
    world_reset();
    (void)kw_dev_init(0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(&kw_dev_aon));
    for (i = 0; i < 300; i++)
        ok += kw_dev_get(&kw_dev_aon) == KW_OK;
    CHECK(ok == 255 && kw_dev_aon.state->refs == 255 && kw_dev_get(&kw_dev_aon) == KW_EBUSY && kw_dev_aon.state->refs == 255);
    while (ok-- > 0u)
        kw_dev_put(&kw_dev_aon);
    CHECK(kw_dev_aon.state->refs == 0);
    kw_dev_put(&kw_dev_aon);                    /* one too many: the count stays at 0 / 한 번 더 반환해도 개수는 0을 유지한다. */
    CHECK(kw_dev_aon.state->refs == 0);
    /* suspend runs in reverse probe order, resume in probe order
     * suspend는 probe의 역순으로, resume은 probe 순서로 실행한다. */
    CHECK(kw_driver_register(&rtmod_drv, KW_DT_COMPAT_RTMOD) == KW_OK && kw_driver_register(&rtbad_drv, KW_DT_COMPAT_RTBAD) == KW_OK);
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0);
    printf("suspend and resume order: %s\n", pm_log);
    CHECK(strlen(pm_log) == 6 && strchr(pm_log, 'b') < strchr(pm_log, 'a') && strchr(pm_log, 'A') < strchr(pm_log, 'B'));
    for (i = 0; i < 3; i++)
        CHECK(pm_log[i] - 'a' == pm_log[5u - i] - 'A');
    /* a refusal: what was suspended before is resumed in probe order, the error is returned, all are ready
     * 거부되면 앞서 중단한 장치를 probe 순서로 재개하고 오류를 반환한다. 모두 준비된 상태가 된다. */
    pm_log[0] = 0;
    rtmod_refuse = 1;
    CHECK(kw_pm_suspend() == KW_EBUSY && kw_dev_is_ready(&kw_dev_dyn0) && kw_dev_is_ready(&kw_dev_dyn1) && kw_dev_is_ready(&kw_dev_dyn2));
    printf("the same with a refusal of dyn0: %s\n", pm_log);
    CHECK(strchr(pm_log, 'A') == NULL && strchr(pm_log, 'b') != NULL && strchr(pm_log, 'B') != NULL && kw_dev_is_ready(&kw_dev_rt0));
    CHECK(kw_sim_violations == 0);
}

/* ---- 1b3: a driver that looks at its device from inside its callbacks ----------------------
 * 1b3은 콜백 안에서 자체 장치를 확인하는 드라이버를 시험한다. */
static char look_log[16];       /* p, s, u, r: probe, suspend, resume, remove
                                 * p, s, u, r은 각각 probe, suspend, resume, remove다. */
static int look_wrong, look_running, look_result;
static void look_note(char c)
{
    char add[2] = { c, 0 };

    if (strlen(look_log) < sizeof look_log - 1u)
        strcat(look_log, add);
}
/* What the core promises about the device while a callback of the driver runs.
 * 드라이버 콜백이 실행되는 동안 코어가 장치에 대해 보장하는 조건 */
static void look(const struct kw_device *dev, char c, uint32_t state, uint32_t flags)
{
    look_note(c);
    look_wrong += kw_dev_state(dev) != state || dev->state->flags != flags || dev->state->refs != 0u;
    look_wrong += kw_dev_get(dev) != KW_ENODEV;                                 /* nobody gets hold of it now
         * 지금은 아무도 참조를 잡을 수 없다. */
    look_wrong += dev->api != (dev->drv->api != NULL ? dev->drv->api : kw_api_none);    /* never NULL in a device in RAM
         * RAM에 있는 장치에서는 절대 NULL이 아니다. */
    look_wrong += kw_pm_suspend() != KW_EBUSY || kw_pm_resume() != KW_EBUSY || kw_dev_init(1) != KW_EBUSY;
    look_wrong += kw_driver_register(&rtbad_drv, KW_DT_COMPAT_RTBAD) != KW_EBUSY || kw_driver_unregister(dev->drv) != KW_EBUSY;
}
static int look_probe(const struct kw_device *dev) { look(dev, 'p', KW_DEV_STARTING, 0); look_running = 1; return KW_OK; }
static int look_suspend(const struct kw_device *dev) { look(dev, 's', KW_DEV_STOPPING, KW_DEV_F_IRQ); look_running = 0; return KW_OK; }
static int look_resume(const struct kw_device *dev) { look(dev, 'u', KW_DEV_STARTING, 0); look_running = 1; return KW_OK; }
static void look_remove(const struct kw_device *dev)
{
    look_note('r');
    look_wrong += dev->state->flags != 0u || dev->state->refs != 0u || kw_dev_get(dev) == KW_OK;
    look_running = 0;
}
static int look_isr(const struct kw_device *dev) { (void)dev; return look_result; }
static struct kw_driver look_drv = {            /* not const: a test takes a callback away
                                                 * 테스트가 콜백을 빼므로 const로 두지 않는다. */
    .isr = look_isr, .probe = look_probe, .remove = look_remove, .suspend = look_suspend, .resume = look_resume,
    .api = &rtmod_ops,
};

static void look_start(void)
{
    world_reset();
    look_log[0] = 0;
    look_wrong = look_running = 0;
    look_result = 1;
    (void)kw_dev_init(0);
    kw_stub_start();
    (void)kw_dev_init(1);
}

static void test_callbacks(void)
{
    look_start();
    /* a device whose provider is not ready: probe() does not run, and the device goes on waiting
     * 공급 장치가 준비되지 않은 장치는 probe()를 실행하지 않고 계속 기다린다. */
    look_drv.api = NULL;                        /* dyn1 is of class none / dyn1은 none 클래스다. */
    CHECK(kw_driver_register(&look_drv, KW_DT_COMPAT_RTBAD) == KW_ENODEV && look_log[0] == 0 && kw_dev_state(&kw_dev_dyn1) == KW_DEV_UNBOUND);
    look_drv.api = &rtmod_ops;
    kw_dev_dyn2.drv = &rtmod_drv;               /* one device for the driver: the letters are those of dyn0
                                                 * 이 드라이버의 장치는 하나다. 문자는 dyn0의 것을 쓴다. */
    CHECK(kw_driver_register(&look_drv, KW_DT_COMPAT_RTMOD) == KW_OK && kw_dev_dyn0.state->flags == KW_DEV_F_IRQ);
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && kw_dev_is_ready(&kw_dev_dyn0));
    CHECK(kw_driver_unregister(&look_drv) == KW_OK && strcmp(look_log, "psur") == 0 && look_wrong == 0);
    CHECK(kw_pm_resume() == 0 && kw_sim_violations == 0);           /* the refused calls have left nothing behind
         * 거부된 호출은 아무것도 남기지 않았다. */
}

/* ---- 1b4: the interrupt controller refuses a line of a device -----------------------------
 * 1b4는 인터럽트 컨트롤러가 장치의 선을 거부하는 경우다. */
#define DYN3_GOOD_LINE 11                       /* the first line of dyn3; it does not have the second one, 70
                                                 * dyn3의 첫 번째 선이다. 두 번째 선인 70번은 컨트롤러에 없다. */
static void test_refused_line(void)
{
    look_drv.api = NULL;                        /* dyn3 is of class none, which has no table / dyn3은 표가 없는 none 클래스다. */
    /* probe() has succeeded and started something: the core has it stopped before the driver goes away
     * probe()가 성공해 무언가 시작되었으므로 코어가 드라이버를 내리기 전에 멈추게 한다. */
    look_start();
    CHECK(kw_driver_register(&look_drv, KW_DT_COMPAT_RTLINE) == KW_EINVAL && strcmp(look_log, "pr") == 0);
    CHECK(look_running == 0 && look_wrong == 0 && kw_dev_dyn3.drv == NULL && kw_dev_dyn3.state->flags == 0);
    CHECK(kw_dev_state(&kw_dev_dyn3) == KW_DEV_FAILED && kw_dev_error(&kw_dev_dyn3) == KW_EINVAL && kw_irq_spurious == 0);
    CHECK(!line_is_on(DYN3_GOOD_LINE));         /* it had been switched on before the other one was refused
                                                 * 다른 선이 거부되기 전에 이미 켜졌다. */
    /* the next try starts from the beginning
     * 다음 시도는 처음부터 시작한다. */
    look_log[0] = 0;
    CHECK(kw_driver_register(&look_drv, KW_DT_COMPAT_RTLINE) == KW_EINVAL && strcmp(look_log, "pr") == 0);
    /* After resume() the device stays bound instead, and remove() comes with the unregister. No line of the simulated
     * controller works at probe() and is refused later: the test makes a suspended device by hand.
     * resume() 뒤에는 장치가 연결을 유지하고 등록 해제 때 remove()가 호출된다. 시뮬레이션 컨트롤러에는 probe()에서 동작하다
     * 나중에 거부되는 선이 없으므로 테스트가 직접 장치를 중단 상태로 만든다. */
    look_log[0] = 0;
    kw_dev_dyn3.drv = &look_drv;
    kw_dev_dyn3.state->state = KW_DEV_SUSPENDED;
    CHECK(kw_pm_resume() == 1 && strcmp(look_log, "u") == 0 && kw_dev_state(&kw_dev_dyn3) == KW_DEV_FAILED);
    CHECK(kw_dev_error(&kw_dev_dyn3) == KW_EINVAL && kw_dev_dyn3.drv == &look_drv && kw_dev_dyn3.state->flags == 0);
    CHECK(!line_is_on(DYN3_GOOD_LINE));
    CHECK(kw_driver_unregister(&look_drv) == KW_OK && strcmp(look_log, "ur") == 0 && look_running == 0 && look_wrong == 0);
    CHECK(kw_dev_state(&kw_dev_dyn3) == KW_DEV_UNBOUND && kw_dev_error(&kw_dev_dyn3) == 0 && kw_sim_violations == 0);
    look_drv.api = &rtmod_ops;
}

/* ---- 1b4b: the data of a device between two drivers -----------------------------------------
 * 1b4b는 드라이버 교체 사이의 장치 데이터다. */
#define FILL_WORDS KW_DT_DATA_WORDS_RTMOD
struct fill_part { uintptr_t other[2]; kw_drv_mutex_t lock; };      /* what a class would have at the start of the data
     * 클래스가 데이터 시작 부분에 둘 내용 */
_Static_assert(sizeof(struct fill_part) < FILL_WORDS * sizeof(uintptr_t), "rtmod: raise data-words in rtmod.json");
static uint32_t fill_dirty, fill_probes, fill_removes;              /* dirty: words that a probe() did not find cleared
     * dirty는 probe()에서 확인했을 때 0으로 지워지지 않은 워드 수다. */
static uint32_t fill_new;                                           /* how often kw_drv_class_part() said "new"
     * kw_drv_class_part()가 "새 항목"이라고 답한 횟수 */
static int fill_error, fill_has_part;

static int fill_probe(const struct kw_device *dev)
{
    struct fill_part *part = dev->data;
    uintptr_t *words = dev->data;
    kw_drv_spin_t *spin = (kw_drv_spin_t *)&words[FILL_WORDS - 1u];
    uint32_t i, key, mine = fill_has_part ? sizeof *part / sizeof *words : 0u;      /* the first word of the driver itself
         * 드라이버 자체의 첫 워드 */

    fill_probes++;
    if (fill_has_part) {
        if (kw_drv_class_part(dev, sizeof *part, &part->lock)) {
            fill_new++;
            fill_dirty += part->other[0] != 0u || part->other[1] != 0u;
        }
        part->other[0]++;
    }
    for (i = mine; i < FILL_WORDS; i++)
        fill_dirty += words[i] != 0u;
    key = kw_drv_spin_lock(spin);               /* all zero = free: a lock that the last driver left taken would hang
                                                 * 모두 0이면 비어 있다. 이전 드라이버가 잠금을 잡은 채 남기면 멈춘다. */
    kw_drv_spin_unlock(spin, key);
    for (i = mine; i < FILL_WORDS; i++)
        words[i] = ~(uintptr_t)0;
    return fill_error;
}
static void fill_remove(const struct kw_device *dev) { (void)dev; fill_removes++; }
static const struct kw_driver fill_drv = { .isr = look_isr, .probe = fill_probe, .remove = fill_remove, .api = &rtmod_ops };

static void test_data_cleared(void)
{
    static struct kw_driver none;
    uint32_t words[2] = { 1, 2 }, i;

    look_start();
    fill_dirty = fill_probes = 0;
    fill_has_part = 0;
    for (i = 0; i < 3u; i++)                    /* what a driver has left, and what a probe() that failed has left
                                                 * 드라이버가 남긴 내용과 실패한 probe()가 남긴 내용 */
        CHECK(kw_driver_register(&fill_drv, KW_DT_COMPAT_RTMOD) == KW_OK && kw_driver_unregister(&fill_drv) == KW_OK);
    fill_error = KW_EIO;
    CHECK(kw_driver_register(&fill_drv, KW_DT_COMPAT_RTMOD) == KW_EIO && kw_driver_register(&fill_drv, KW_DT_COMPAT_RTMOD) == KW_EIO);
    fill_error = 0;
    CHECK(kw_driver_register(&rtmod_drv, KW_DT_COMPAT_RTMOD) == KW_OK && ((struct rtmod_data *)kw_dev_dyn0.data)->irqs == 0);
    CHECK(kw_driver_unregister(&rtmod_drv) == KW_OK && fill_probes == 10 && fill_dirty == 0);
    /* a built-in device keeps its data over a suspend; it is zero at reset only
     * 내장 장치는 중단 중에도 데이터를 유지한다. 리셋할 때만 0이 된다. */
    CHECK(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK && kw_test_put(&kw_dev_rt0, words, 2) == KW_OK);
    i = rt0_data()->irqs;
    CHECK(i != 0u && kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && rt0_data()->irqs == i);

    /* class none has no table: a driver that brings one is refused, and the device never has the api NULL
     * none 클래스에는 표가 없다. 표를 가져오는 드라이버는 거부하며 장치의 api가 NULL이 되는 일은 없다. */
    CHECK(kw_driver_register(&rtmod_drv, KW_DT_COMPAT_RTMOD) == KW_OK);     /* the provider of dyn1 / dyn1의 공급 장치 */
    none = rtbad_drv;
    none.api = &rtmod_ops;
    none.probe = look_probe;
    CHECK(kw_driver_register(&none, KW_DT_COMPAT_RTBAD) == KW_EINVAL && look_log[0] == 0 && waits(&kw_dev_dyn1));
    CHECK(kw_driver_register(&rtbad_drv, KW_DT_COMPAT_RTBAD) == KW_OK && kw_dev_dyn1.api == kw_api_none && kw_dev_dyn1.drv == &rtbad_drv);
    CHECK(kw_driver_unregister(&rtbad_drv) == KW_OK && kw_driver_unregister(&rtmod_drv) == KW_OK && kw_sim_violations == 0);
}

/* The part of a class in the data, whose lock threads take without a reference: it exists from the first probe() on, and no
 * driver goes while somebody has the lock.
 * 데이터의 클래스 부분이다. 스레드가 참조 없이 이 부분의 잠금을 잡는다. 첫 probe()부터 존재하며 누군가 잠금을 잡고 있을 때는
 * 어떤 드라이버도 내려가지 않는다. */
static void test_class_part(void)
{
    struct fill_part *part = kw_dev_dyn0.data;
    kw_drv_mutex_t builtin;
    uint64_t t0;

    look_start();
    fill_dirty = fill_probes = fill_removes = fill_new = 0;
    fill_has_part = 1;
    CHECK(kw_driver_register(&fill_drv, KW_DT_COMPAT_RTMOD) == KW_OK && fill_new == 2 && kw_mutex_idle(&part->lock));
    t0 = kw_sim_time_us();
    CHECK(kw_driver_unregister(&fill_drv) == KW_OK && kw_sim_time_us() == t0 && fill_removes == 2);     /* nobody has it: no wait
         * 아무도 잡지 않아 기다리지 않는다. */
    /* a thread that found the device ready takes the lock now; the next probe() leaves it in its hands
     * 장치가 준비된 것을 본 스레드가 지금 잠금을 잡는다. 다음 probe()에서도 그 스레드가 계속 보유한다. */
    CHECK(kw_drv_mutex_lock(&part->lock) == KW_OK && !kw_dev_is_ready(&kw_dev_dyn0));
    CHECK(kw_driver_register(&fill_drv, KW_DT_COMPAT_RTMOD) == KW_OK && part->lock.owner == kw_thread_self() && part->lock.nest == 1);
    CHECK(fill_dirty == 0 && fill_probes == 4 && fill_new == 2 && part->other[0] == 2);
    /* it does not give the lock back: the unregister waits, says so, and the driver has to stay
     * 잠금을 돌려주지 않으면 등록 해제가 기다린 뒤 이를 알리며 드라이버는 남아야 한다. */
    t0 = kw_sim_time_us();
    CHECK(kw_driver_unregister(&fill_drv) == KW_EBUSY && fill_removes == 4);
    CHECK(kw_sim_time_us() - t0 >= KW_CFG_MOD_KILL_WAIT_MS * 1000u && kw_sim_time_us() - t0 <= (KW_CFG_MOD_KILL_WAIT_MS + 1u) * 1000u);
    CHECK(kw_dev_state(&kw_dev_dyn0) == KW_DEV_FAILED && kw_dev_error(&kw_dev_dyn0) == KW_EBUSY && kw_dev_dyn0.drv == &fill_drv);
    CHECK(kw_dev_state(&kw_dev_dyn2) == KW_DEV_FAILED && kw_dev_dyn2.drv == &fill_drv && kw_dev_dyn0.state->flags == 0);
    CHECK(kw_dev_get(&kw_dev_dyn0) == KW_ENODEV && kw_driver_register(&fill_drv, KW_DT_COMPAT_RTMOD) == KW_EEXIST && fill_probes == 4);
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && kw_dev_state(&kw_dev_dyn0) == KW_DEV_FAILED);  /* no sequence is left running
         * 진행 중인 작업 순서가 남지 않았다. */
    CHECK(kw_driver_unregister_range(&fill_drv, &fill_drv + 1) == KW_EBUSY && fill_removes == 4);      /* remove() has run
         * remove()가 실행되었다. */
    kw_drv_mutex_unlock(&part->lock);
    t0 = kw_sim_time_us();
    CHECK(kw_driver_unregister_range(&fill_drv, &fill_drv + 1) == KW_OK && waits(&kw_dev_dyn0) && waits(&kw_dev_dyn2));
    CHECK(kw_sim_time_us() == t0 && fill_removes == 4 && kw_dev_state(&kw_dev_dyn0) == KW_DEV_UNBOUND && kw_dev_error(&kw_dev_dyn0) == 0);
    /* a probe() that fails leaves the part, too
     * probe()가 실패해도 이 부분은 남긴다. */
    fill_error = KW_EIO;
    CHECK(kw_drv_mutex_lock(&part->lock) == KW_OK && kw_driver_register(&fill_drv, KW_DT_COMPAT_RTMOD) == KW_EIO);
    fill_error = 0;
    CHECK(part->lock.owner == kw_thread_self() && kw_driver_register(&fill_drv, KW_DT_COMPAT_RTMOD) == KW_OK && fill_dirty == 0);
    kw_drv_mutex_unlock(&part->lock);
    CHECK(fill_new == 2 && kw_driver_unregister(&fill_drv) == KW_OK && fill_removes == 6);              /* removed anew
         * 다시 제거했다. */
    /* a built-in device is probed once: its part is always new; a class without a lock
     * 내장 장치는 probe가 한 번이므로 해당 부분이 항상 새것이다. 잠금 없는 클래스도 시험한다. */
    memset(&builtin, 0x55, sizeof builtin);
    CHECK(kw_drv_class_part(&kw_dev_rt0, sizeof builtin, &builtin) == 1 && kw_mutex_idle(&builtin));
    CHECK(kw_drv_class_part(&kw_dev_rt0, 4, NULL) == 1 && kw_sim_violations == 0);
    fill_has_part = 0;
}

/* ---- 1b5: a line that finds no work is masked, whatever the other lines do ------------------
 * 1b5에서는 다른 선의 동작과 관계없이 처리할 일이 없는 선을 마스킹한다. */
static uint32_t empty_runs(uint32_t every)      /* of the line of dyn1 until the core masks it; dyn0 has work after every n-th
                                                 * 코어가 마스킹할 때까지 dyn1의 선을 처리한다. n번째마다 dyn0에 할 일이
                                                 * 생긴다. */
{
    uint32_t i;

    look_start();
    CHECK(kw_driver_register(&look_drv, KW_DT_COMPAT_RTMOD) == KW_OK && kw_driver_register(&rtbad_drv, KW_DT_COMPAT_RTBAD) == KW_OK);
    for (i = 1; i <= 100000u; i++) {
        kw_irq_dispatch(KW_DT_DYN1_IRQ);
        if (kw_irq_spurious != 0u)
            break;
        if (every != 0u && i % every == 0u)
            kw_irq_dispatch(KW_DT_DYN0_IRQ);
    }
    CHECK(rtbad_isrs == i && kw_irq_spurious == 1 && kw_irq_spurious_line == KW_DT_DYN1_IRQ);
    CHECK(!line_is_on(KW_DT_DYN1_IRQ) && line_is_on(KW_DT_DYN0_IRQ));           /* only the idle line is off
         * 유휴 선만 꺼져 있다. */
    return i;
}

static void test_idle_guard(void)
{
    uint32_t i, rounds = 0;

    CHECK(empty_runs(0) == KW_IRQ_IDLE_LIMIT);
    CHECK(empty_runs(50) == KW_IRQ_IDLE_LIMIT && empty_runs(99) == KW_IRQ_IDLE_LIMIT && empty_runs(1) == KW_IRQ_IDLE_LIMIT);
    /* "in a row": one run with work, and the line has its hundred empty ones again
     * "연속"이 기준이므로 한 번이라도 일을 처리하면 다시 빈 실행 100번이 허용된다. */
    look_start();
    CHECK(kw_driver_register(&look_drv, KW_DT_COMPAT_RTMOD) == KW_OK);
    for (i = 1; i <= 10u * KW_IRQ_IDLE_LIMIT; i++) {
        look_result = i % KW_IRQ_IDLE_LIMIT == 0u;
        kw_irq_dispatch(KW_DT_DYN0_IRQ);
    }
    CHECK(kw_irq_spurious == 0);
    look_result = 0;
    for (i = 1; i < KW_IRQ_IDLE_LIMIT; i++)
        kw_irq_dispatch(KW_DT_DYN0_IRQ);
    CHECK(kw_irq_spurious == 0);
    kw_irq_dispatch(KW_DT_DYN0_IRQ);
    CHECK(kw_irq_spurious == 1 && kw_irq_spurious_line == KW_DT_DYN0_IRQ && kw_dev_is_ready(&kw_dev_dyn0));
    /* a line that the core switches on starts from zero: empty runs do not add up over many suspends
     * 코어가 선을 켜면 0부터 센다. 여러 번 중단하는 사이에 빈 실행 횟수가 누적되지 않는다. */
    look_start();
    look_result = 0;
    CHECK(kw_driver_register(&look_drv, KW_DT_COMPAT_RTMOD) == KW_OK);
    for (i = 0; i < 2u * KW_IRQ_IDLE_LIMIT; i++) {
        kw_irq_dispatch(KW_DT_DYN0_IRQ);        /* what a poll in resume() leaves behind / resume() 안에서 폴링한 뒤 남는 상태 */
        rounds += kw_pm_suspend() == KW_OK && kw_pm_resume() == 0;
    }
    CHECK(rounds == 2u * KW_IRQ_IDLE_LIMIT && kw_irq_spurious == 0);
    for (i = 1; i <= KW_IRQ_IDLE_LIMIT; i++)
        kw_irq_dispatch(KW_DT_DYN0_IRQ);
    CHECK(kw_irq_spurious == 1 && !line_is_on(KW_DT_DYN0_IRQ));
    /* and a round of suspend and resume switches a masked line on again
     * 중단과 재개를 한 번 거치면 마스킹된 선도 다시 켜진다. */
    kw_irq_spurious = 0;
    look_result = 1;
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0);
    CHECK(line_is_on(KW_DT_DYN0_IRQ) && kw_irq_spurious == 0 && kw_sim_violations == 0);
    /* the hook of the SoC is asked before the line is masked; if it serves the line, the count starts again
     * 선을 마스킹하기 전에 SoC 훅에 묻는다. 훅이 처리하면 처음부터 다시 센다. */
    look_result = 0;
    soc_shares = KW_DT_DYN0_IRQ;
    soc_irqs = 0;
    for (i = 0; i < 3u * KW_IRQ_IDLE_LIMIT; i++)
        kw_irq_dispatch(KW_DT_DYN0_IRQ);
    CHECK(soc_irqs == 3 && kw_irq_spurious == 0 && line_is_on(KW_DT_DYN0_IRQ));
    soc_shares = 0xFFFFFFFFu;
    kw_irq_dispatch(1);                         /* a line below the end of the table that belongs to nobody: masked at once
                                                 * 표 안에 있지만 주인이 없는 선은 즉시 마스킹한다. */
    CHECK(kw_irq_devs[1] == NULL && kw_irq_spurious == 1 && kw_irq_spurious_line == 1);
    kw_irq_dispatch(KW_DT_NUM_IRQS);            /* the first line that the tables do not have / 표에 없는 첫 번째 선 */
    CHECK(kw_irq_spurious == 2 && kw_irq_spurious_line == KW_DT_NUM_IRQS);
}

/* ---- 1c: arrays and rows of a generated configuration ---------------------------------
 * 1c는 생성된 설정의 배열과 표의 행을 확인한다. */
static void test_tables(void)
{
    const struct rttab_cfg *c = kw_dev_tab0.cfg;

    CHECK(c->nweights == 3 && c->weights[0] == 1 && c->weights[2] == 0xFFFF && c->extra == NULL && c->nextra == 0);
    CHECK(c->ngates == 3 && c->gates[0].bit == 3 && c->gates[0].src == &kw_dev_rt0 && c->gates[0].flags == RTTAB_GATES_F_CRITICAL);
    CHECK(c->gates[1].bit == 5 && c->gates[1].div == 4 && c->gates[1].flags == RTTAB_GATES_F_INV && c->gates[2].bit == 9 &&
          c->gates[2].div == 1 && c->gates[2].src == NULL);
    /* what a driver sizes its data with: the rows of the largest table of this image
     * 드라이버가 데이터 크기를 정할 때 쓰는 이 이미지에서 가장 큰 표의 행 수 */
    CHECK(RTTAB_GATES_MAX == 3);
#if KW_DT_NUM_PARTITIONS != 0 || KW_DT_NUM_STORAGE != 0 || KW_DT_DMA_SLOTS != 0
    CHECK(!"this board has neither partitions nor DMA channels");
#endif
}

/* ---- 1d: a bus master, request lines, latched interrupts, buffers that stay mapped ----------
 * 1d는 버스 마스터, 요청 선, 래치된 인터럽트, 매핑을 유지하는 버퍼를 시험한다. */
static uint32_t nested_len;
static uint32_t nest_read(void *model, uint32_t off, uint32_t width)
{
    uint32_t v = 1;

    (void)model; (void)off; (void)width;
    CHECK(kw_sim_host_env.master_read(NULL, 0x80000000u + nested_len, 4, &v) == KW_EINVAL);   /* not allowed from here
         * 여기서는 허용되지 않는다. */
    return v;
}
static void nest_write(void *model, uint32_t off, uint32_t width, uint32_t value) { (void)model; (void)off; (void)width; (void)value; }
static const struct kw_sim_model_ops nest_ops = { nest_read, nest_write, NULL };

static void bm_start(uint32_t src, uint32_t dst, uint32_t count, uint32_t ctrl)
{
    kw_reg_write32(KW_DT_BM0_REG_BASE + BM_SRC, src);
    kw_reg_write32(KW_DT_BM0_REG_BASE + BM_DST, dst);
    kw_reg_write32(KW_DT_BM0_REG_BASE + BM_COUNT, count);
    kw_reg_write32(KW_DT_BM0_REG_BASE + BM_CTRL, ctrl | BM_CTRL_START);
}

static void test_bus_master(void)
{
    static KW_DMA_BUF(a, 48);
    static KW_DMA_BUF(b, 48);
    static const struct kw_sim_region rn = { 0x9000u, 0x20u, &nest_ops, NULL, "nest" };
    struct kw_sim_model_cfg cfg = { .irq = { KW_DT_RT0_IRQ }, .param = { 12u + 1u } };
    uint32_t src = 0, dst = 0, i, v;

    world_reset();
    regtest_model_init(&m0, &kw_sim_host_env, &cfg);    /* drives request line 12 while its FIFO has room
                                                         * FIFO에 여유가 있는 동안 요청 선 12를 구동한다. */
    CHECK(kw_sim_req_get(NULL, 12) == 1 && kw_sim_req_get(NULL, 13) == 0);
    /* memory to memory: nothing moves inside the register write, one word per step of time
     * 메모리 간 전송에서는 레지스터 쓰기 도중 아무것도 옮기지 않고 시간 단계마다 한 워드씩 옮긴다. */
    for (i = 0; i < sizeof a; i++)
        a[i] = (uint8_t)(i * 7u);
    memset(b, 0, sizeof b);
    CHECK(kw_dma_map(a, sizeof a, KW_DMA_TO_DEVICE, &src) == KW_OK && kw_dma_map(b, sizeof b, KW_DMA_FROM_DEVICE, &dst) == KW_OK);
    bm_start(src, dst, 12, BM_CTRL_SRC_INC | BM_CTRL_DST_INC);
    CHECK(kw_reg_read32(KW_DT_BM0_REG_BASE + BM_COUNT) == 12);
    CHECK(kw_reg_poll32(KW_DT_BM0_REG_BASE + BM_STATUS, BM_STATUS_DONE, BM_STATUS_DONE, 20) == KW_OK && kw_sim_irq_level(KW_DT_BM0_IRQ) == 1);
    kw_dma_unmap(b, sizeof b, KW_DMA_FROM_DEVICE, dst);
    CHECK(memcmp(a, b, 48) == 0 && kw_sim_violations == 0);
    /* memory to the FIFO of another model, paced by its request line: it stops at 8 words until the CPU reads
     * 메모리에서 다른 모델의 FIFO로 요청 선에 맞춰 전송한다. 8워드가 차면 CPU가 읽을 때까지 멈춘다. */
    kw_reg_write32(KW_DT_BM0_REG_BASE + BM_STATUS, BM_STATUS_DONE);
    bm_start(src, KW_DT_RT0_REG_BASE + RT_DATA, 12, BM_CTRL_SRC_INC | BM_CTRL_USE_REQ | (12u << 8));
    for (i = 0; i < 30; i++)
        kw_sim_time_advance(1);
    CHECK(kw_reg_read32(KW_DT_BM0_REG_BASE + BM_COUNT) == 4 && kw_sim_req_get(NULL, 12) == 0);
    for (i = 0; i < 12; i++) {
        memcpy(&v, a + 4u * i, 4);
        CHECK(kw_reg_read32(KW_DT_RT0_REG_BASE + RT_DATA) == v);
        kw_sim_time_advance(1);
    }
    kw_sim_time_advance(1);
    CHECK(kw_reg_read32(KW_DT_BM0_REG_BASE + BM_STATUS) == BM_STATUS_DONE && kw_sim_violations == 0);
    /* errors: an address where nothing is, the master's own registers, against the direction of the mapping
     * 오류 조건은 빈 주소, 마스터 자체 레지스터, 매핑 반대 방향 접근이다. */
    kw_reg_write32(KW_DT_BM0_REG_BASE + BM_STATUS, BM_STATUS_DONE);
    bm_start(0x9100u, src, 1, 0);
    kw_sim_time_advance(1);
    CHECK(kw_reg_read32(KW_DT_BM0_REG_BASE + BM_STATUS) == BM_STATUS_ERR && kw_sim_violations == 1);
    bm_start(KW_DT_BM0_REG_BASE + BM_COUNT, src, 1, 0);
    kw_sim_time_advance(1);
    CHECK(kw_sim_violations == 2);
    bm_start(src, src, 1, 0);
    kw_sim_time_advance(1);
    CHECK(kw_sim_violations == 3 && strstr(kw_sim_last_violation(), "KW_DMA_FROM_DEVICE") != NULL);
    /* a model reached by a master must not master the bus itself; a master access only from tick()
     * 마스터가 접근한 모델은 스스로 버스 마스터가 되면 안 된다. 마스터 접근은 tick()에서만 허용한다. */
    CHECK(kw_sim_bus_map(&rn) == KW_OK);
    nested_len = src - 0x80000000u;
    bm_start(0x9000u, KW_DT_RT0_REG_BASE + RT_DATA, 1, 0);
    kw_sim_time_advance(1);
    CHECK(kw_sim_violations == 4 && kw_reg_read32(KW_DT_RT0_REG_BASE + RT_DATA) == 0);         /* the nested access read 0
         * 중첩 접근에서 0을 읽었다. */
    v = 5;
    CHECK(kw_sim_bus_master_read(NULL, src, 4, &v) == KW_EINVAL && v == 0 && kw_sim_violations == 5);
    kw_dma_unmap(a, sizeof a, KW_DMA_TO_DEVICE, src);
    CHECK(kw_sim_dma_live() == 0);
    kw_sim_violations = 0;

    /* a list that stays mapped: the device sees a change only after sync_for_device, the CPU only after sync_for_cpu
     * 매핑을 유지하는 목록이다. 변경 내용은 장치에는 sync_for_device 뒤에, CPU에는 sync_for_cpu 뒤에만 보인다. */
    memset(a, 0, sizeof a);
    CHECK(kw_dma_map(a, sizeof a, KW_DMA_BIDIRECTIONAL, &src) == KW_OK && a[0] == 0xDD);
    kw_dma_sync_for_cpu(src, sizeof a, KW_DMA_BIDIRECTIONAL);
    CHECK(a[0] == 0 && a[47] == 0);
    a[KW_DMA_ALIGN % 48u] = 0x5A;                       /* first byte of the second unit (of the first one if there is only one)
                                                         * 두 번째 단위의 첫 바이트다. 단위가 하나뿐이면 첫 번째 단위를 쓴다. */
    bm_start(src + KW_DMA_ALIGN % 48u, KW_DT_RT0_REG_BASE + RT_DATA, 1, 0);
    kw_sim_time_advance(1);
    CHECK(kw_reg_read32(KW_DT_RT0_REG_BASE + RT_DATA) == 0);            /* forgotten sync: the old content
         * 동기화를 빠뜨리면 이전 내용이 보인다. */
    kw_dma_sync_for_device(src, sizeof a, KW_DMA_BIDIRECTIONAL);
    bm_start(src + KW_DMA_ALIGN % 48u, KW_DT_RT0_REG_BASE + RT_DATA, 1, 0);
    kw_sim_time_advance(1);
    CHECK(kw_reg_read32(KW_DT_RT0_REG_BASE + RT_DATA) == 0x5A && a[0] == 0xDD);
    CHECK(kw_sim_violations == 0);
    kw_dma_sync_for_cpu(src + 1u, KW_DMA_ALIGN, KW_DMA_BIDIRECTIONAL);  /* not aligned / 정렬되지 않았다. */
    kw_dma_sync_for_cpu(src, sizeof a, KW_DMA_FROM_DEVICE);             /* not the direction of the mapping
         * 매핑한 방향이 아니다. */
    kw_dma_sync_for_cpu(src, sizeof a + KW_DMA_ALIGN, KW_DMA_BIDIRECTIONAL);    /* longer than the mapping / 매핑보다 길다. */
    CHECK(kw_sim_violations == 3);
    kw_dma_unmap(a, sizeof a, KW_DMA_BIDIRECTIONAL, src);
    CHECK(a[KW_DMA_ALIGN % 48u] == 0x5A && kw_sim_dma_live() == 0);
    kw_sim_violations = 0;

    /* a latched line is delivered once, when it is enabled; raising it never runs a handler
     * 래치된 선은 활성화될 때 한 번 전달된다. 신호를 올리는 동작 자체는 핸들러를 실행하지 않는다. */
    (void)kw_dev_init(0);
    kw_stub_start();
    v = kw_stub_isr_count();
    kw_sim_irq_raise(KW_DT_RT0_IRQ);
    CHECK(kw_stub_isr_count() == v);
    kw_sim_time_advance(1);
    CHECK(kw_stub_isr_count() == v + 1 && kw_sim_irq_next() < 0 && kw_irq_spurious == 0);

    /* a line of hardware without a driver: the SoC hook serves it, and the line stays on
     * 드라이버 없는 하드웨어의 선은 SoC 훅이 처리하며 선은 켜져 있다. */
    v = soc_irqs;
    kw_reg_write32(KW_DT_BM0_REG_BASE + BM_STATUS, BM_STATUS_DONE | BM_STATUS_ERR);
    CHECK(kw_sim_irq_level(KW_DT_BM0_IRQ) == 0 && kw_arch_irq_enable(KW_DT_BM0_IRQ, 0) == KW_OK);
    kw_sim_irq_raise(KW_DT_BM0_IRQ);
    kw_sim_time_advance(1);
    CHECK(soc_irqs == v + 1 && kw_irq_spurious == 0);
    kw_sim_irq_raise(KW_DT_BM0_IRQ);
    kw_sim_time_advance(1);
    CHECK(soc_irqs == v + 2 && kw_irq_spurious == 0);           /* it was not masked / 마스킹되지 않았다. */
    kw_arch_irq_disable(KW_DT_BM0_IRQ);
}

/* ---- 2: the hardware fails after the n-th register access of an operation ---------
 * 2단계에서는 작업 중 n번째 레지스터 접근 뒤 하드웨어가 실패한다. */
static void kill_model(void *arg) { regtest_model_kill(arg); }
static void freeze_model(void *arg) { regtest_model_freeze(arg); }
static uint32_t storms;

/* One operation with the fault injected after access n (0: no fault).
 * Returns the result; *accesses is the number of register accesses it made.
 * n번째 접근 뒤 오류를 주입해 작업 하나를 실행한다. 0이면 오류를 넣지 않는다. 작업 결과를 반환하고 *accesses에 레지스터 접근
 * 횟수를 넣는다. */
static int faulty_run(uint32_t n, void (*fault)(void *arg), int boot, uint32_t *accesses)
{
    static KW_DMA_BUF(buf, 64);
    uint32_t bus;
    uint64_t a0;
    int r;

    world_reset();
    (void)kw_dev_init(0);
    if (!boot) {
        kw_stub_start();
        (void)kw_dev_init(1);
    }
    memset(buf, 0, 64);
    CHECK(kw_dma_map(buf, 64, KW_DMA_FROM_DEVICE, &bus) == KW_OK);
    kw_reg_write32(rt0_base() + RT_DMA_ADDR, bus);
    a0 = kw_sim_access_count();
    if (n != 0u)
        kw_sim_at_access(n, fault, &m0);
    r = kw_test_run(&kw_dev_rt0, RT_CTRL_DMA_RX, 3000);
    *accesses = (uint32_t)(kw_sim_access_count() - a0);
    kw_dma_unmap(buf, 64, KW_DMA_FROM_DEVICE, bus);
    /* Whatever happened: a defined result, the lock released, nothing left mapped, no rule broken.
     * 어떤 일이 있어도 정의된 결과를 반환하고 잠금을 풀며 매핑을 남기거나 규칙을 어기지 않는다. */
    CHECK(r == KW_OK || r == KW_EIO || r == KW_ETIMEOUT);
    CHECK(kw_sim_dma_live() == 0);
    if (kw_sim_violations != 0u) {
        /* The only rule a failing device may make the system break: a stuck device that keeps its
         * interrupt asserted. The bus reports the storm and shuts the line; a real chip needs its watchdog.
         * 장치 고장으로 시스템이 규칙을 어길 수 있는 유일한 경우는 멈춘 장치가 인터럽트 신호를 계속 유지할 때다. 버스는 폭주를
         * 보고하고 선을 차단한다. 실제 칩에서는 워치독이 필요하다. */
        CHECK(fault == freeze_model && kw_sim_violations == 1 && strstr(kw_sim_last_violation(), "storm") != NULL);
        storms++;
    }
    CHECK(((struct regtest_data *)kw_dev_rt0.data)->lock.nest == 0 && kw_dev_is_ready(&kw_dev_rt0));
    if (r == KW_OK)
        CHECK(buf[0] == 0x40 && buf[63] == 0x7F);
    return r;
}

static void test_fault_sweep(void)
{
    uint32_t mode, boot, n, total, acc, ok = 0, eio = 0, timeout = 0, runs = 0;
    int r;

    for (boot = 0; boot < 2; boot++) {
        CHECK(faulty_run(0, NULL, (int)boot, &total) == KW_OK);     /* how many accesses an undisturbed operation makes
             * 방해받지 않은 작업의 접근 횟수 */
        for (mode = 0; mode < 2; mode++)
            for (n = 1; n <= total + 1u; n++) {
                r = faulty_run(n, mode ? freeze_model : kill_model, (int)boot, &acc);
                ok += r == KW_OK;
                eio += r == KW_EIO;
                timeout += r == KW_ETIMEOUT;
                runs++;
            }
    }
    printf("fault after every register access of one operation: %u runs: %u ok, %u I/O error, %u time-out, %u interrupt storms\n",
           runs, ok, eio, timeout, storms);
    CHECK(ok >= 1 && eio >= 1 && timeout >= 1 && storms == 1);
}

/* ---- 3: the completion interrupt arrives after the n-th access ------------------------
 * 3단계에서는 n번째 접근 뒤 완료 인터럽트가 온다. */
static void complete_now(void *arg) { ((struct regtest_model *)arg)->done_at = 0; }

static void test_interrupt_position_sweep(void)
{
    uint32_t n, boot;

    for (boot = 0; boot < 2; boot++)
        for (n = 1; n <= 12; n++) {
            world_reset();
            (void)kw_dev_init(0);
            if (!boot) {
                kw_stub_start();
                (void)kw_dev_init(1);
            }
            set_delay(200);                         /* without the hook the operation would take 20 ms
                                                     * 훅이 없으면 작업에 20 ms가 걸린다. */
            kw_sim_at_access(n, complete_now, &m0);
            CHECK(kw_test_run(&kw_dev_rt0, 0, 30000) == KW_OK);
            CHECK(rt0_data()->irqs == 1 && m0.starts == 1 && kw_sim_violations == 0 && kw_drv_irq_missed == 0);
            CHECK(kw_sim_irq_level(KW_DT_RT0_IRQ) == 0 && regtest_model_reg(&m0, RT_STATUS) == 0);
        }
}

/* ---- 4: misuse that the kernel stand-in reports ------------------------------------------
 * 4단계는 커널 대역이 보고하는 잘못된 사용을 확인한다. */
static void test_rule_checks(void)
{
    static kw_spinlock_t sl;
    static kw_mutex_t mu;
    uint32_t key, bits;
    uint64_t t0;

    world_reset();
    kw_stub_start();
    kw_mutex_init(&mu);
    key = kw_spin_lock(&sl);
    (void)kw_mutex_lock(&mu, KW_FOREVER);           /* blocking call under a spinlock / 스핀락을 잡고 블록되는 호출을 한다. */
    CHECK(kw_sim_violations == 1);
    CHECK(kw_thread_notify_wait(1, 1, &bits) == KW_EISR && kw_sim_violations == 2);
    kw_spin_unlock(&sl, key);
    (void)kw_mutex_unlock(&mu);
    kw_sim_violations = 2;
    CHECK(kw_mutex_unlock(&mu) == KW_EPERM && kw_sim_violations == 3);
    /* a driver call with interrupts masked: refused at once, the operation stopped, no endless wait
     * 인터럽트를 마스킹한 채 드라이버를 호출하면 즉시 거부하고 작업을 멈춘다. 끝없이 기다리지 않는다. */
    world_reset();
    (void)kw_dev_init(0);
    kw_stub_start();
    t0 = kw_sim_time_us();
    key = kw_irq_lock();
    CHECK(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_EISR && kw_sim_time_us() == t0);
    kw_irq_unlock(key);
    kw_sim_time_advance(1000);
    CHECK(rt0_data()->irqs == 0 && kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK && rt0_data()->irqs == 1);
}

/* ---- 5: waiting for a slow device ----------------------------------------------------------
 * 5단계는 느린 장치 대기다. */
static void test_sleep(void)
{
    const uint32_t tick = 1000000u / KW_CFG_TICK_HZ;
    uint64_t t0;
    uint32_t key;

    world_reset();
    CHECK(kw_drv_can_block() == 0);             /* boot: nothing schedules, the call spins
                                                 * 부팅 중에는 스케줄링이 없어 호출이 반복해서 기다린다. */
    t0 = kw_sim_time_us();
    kw_drv_sleep(2500);
    CHECK(kw_sim_time_us() - t0 >= 2500 && kw_sim_time_us() - t0 < 2500 + tick);
    kw_stub_start();
    CHECK(kw_drv_can_block() == 1);             /* thread: whole ticks, two more at most
                                                 * 스레드에서는 틱 단위로 최대 두 틱 더 걸린다. */
    t0 = kw_sim_time_us();
    kw_drv_sleep(2 * tick + 1);
    CHECK(kw_sim_time_us() - t0 >= 2 * tick + 1 && kw_sim_time_us() - t0 <= 5 * tick);
    key = kw_irq_lock();
    CHECK(kw_drv_can_block() == 0);
    t0 = kw_sim_time_us();
    kw_drv_sleep(100);
    CHECK(kw_sim_time_us() - t0 >= 100 && kw_sim_time_us() - t0 < tick);
    kw_irq_unlock(key);
    CHECK(kw_sim_violations == 0);
}

int main(void)
{
    test_life();
    test_range();
    test_errors();
    test_callbacks();
    test_refused_line();
    test_data_cleared();
    test_class_part();
    test_idle_guard();
    test_tables();
    test_bus_master();
    test_fault_sweep();
    test_interrupt_position_sweep();
    test_rule_checks();
    test_sleep();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

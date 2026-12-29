/* Program for the instruction simulator, compiled for the Cortex-M0 and the Cortex-M3: driver core, waits, DMA mapping and
 * the synthetic driver as real machine code, with interrupts through the vector table and the NVIC, against the C models of tests/models.
 * The two stand-ins below are what the architecture layer and the kernel give an image; the rest is the test.
 * test_main() returns 0, or the number of the line whose check failed.
 * Cortex-M0와 Cortex-M3용으로 컴파일하는 명령어 시뮬레이터 프로그램이다. 드라이버 코어, 대기, DMA 매핑, 가상 드라이버를 실제
 * 기계어로 실행해 tests/models의 C 모델과 시험한다. 인터럽트는 벡터 테이블과 NVIC를 거친다. 아래 두 대역이 아키텍처 계층과
 * 커널의 역할을 하고 나머지가 테스트다. test_main()은 0 또는 검사에 실패한 줄 번호를 반환한다. */
#include <kw/kw.h>
#include <kw/arch/arm/sysreg.h>
#include <kw/dma_map.h>
#include <kw/kw_module.h>               /* kw_mod_base() / kw_mod_base() 사용 */
#include <kw/drv_arch.h>
#include "devicetree_generated.h"
#include "busmaster_model.h"            /* the registers of the bus master / 버스 마스터의 레지스터 */
#include "regtest.h"

#define MUST(c) do { if (!(c)) return __LINE__; } while (0)

#define TIME_US   (*(volatile uint32_t *)0x40002000u)   /* virtual microseconds, a register of the test bench
                                                         * 테스트 환경의 레지스터가 나타내는 가상 시간(마이크로초) */
#define NVIC_ISER (*(volatile uint32_t *)0xE000E100u)
#define NVIC_ICER (*(volatile uint32_t *)0xE000E180u)
#define NVIC_ISPR (*(volatile uint32_t *)0xE000E200u)
#define NVIC_ICPR (*(volatile uint32_t *)0xE000E280u)
#define NVIC_IPR(n) (*(volatile uint32_t *)(0xE000E400u + 4u * (n)))
#define TICK_US   (1000000u / KW_CFG_TICK_HZ)
#define FREE_LINE 9u                    /* a line that the devicetree gives to nobody
                                         * devicetree에서 아무에게도 배정하지 않은 라인 */

int test_main(void);
void irq_entry(void);

/* ---- stand-in for the architecture layer (one core) ---------------------------------------------------
 * ---- 아키텍처 계층 대역(코어 하나) */
int kw_arch_irq_enable(uint32_t line, uint32_t prio)
{
    uint32_t shift = (line & 3u) * 8u + 6u;     /* 2 priority bits, bits 7:6 of each byte; words only
                                                 * 각 바이트의 비트 7:6이 우선순위 2비트다. 워드로만 접근한다. */

    if (line >= KW_DT_IRQ_LINES || prio >= KW_DT_IRQ_PRIO_LEVELS)
        return KW_EINVAL;
    NVIC_IPR(line / 4u) = (NVIC_IPR(line / 4u) & ~(3u << shift)) | (prio << shift);
    NVIC_ISER = 1u << line;
    return KW_OK;
}
void kw_arch_irq_disable(uint32_t line) { if (line < KW_DT_IRQ_LINES) NVIC_ICER = 1u << line; }
void kw_arch_irq_sync(uint32_t line) { (void)line; }
void kw_arch_irq_pend(uint32_t line) { (void)line; }                /* no driver of this image asks for it
     * 이 이미지에서 요청하는 드라이버가 없다. */
void kw_arch_busy_wait(uint32_t us)
{
    uint32_t t = TIME_US;

    while ((uint32_t)(TIME_US - t) < us) {
    }
}
void irq_entry(void) { kw_irq_dispatch(kw_arm_ipsr_get() - 16u); }      /* IPSR = 16 + line / IPSR은 16 + 라인 번호다. */

/* The SoC's hook: the bus master has a line and no driver.
 * SoC 훅이다. 버스 마스터에 라인은 있고 드라이버는 없다. */
static volatile uint32_t bm_irqs;
int kw_soc_irq(uint32_t line)
{
    uint32_t st;

    if (line != KW_DT_BM0_IRQ)
        return 0;
    st = kw_reg_read32(KW_DT_BM0_REG_BASE + BM_STATUS);
    if (st != 0u) {                     /* 0: the controller has remembered a cause that is served already
                                         * 0이면 컨트롤러가 이미 처리한 원인을 기억하고 있다. */
        kw_reg_write32(KW_DT_BM0_REG_BASE + BM_STATUS, st);
        bm_irqs++;
    }
    return 1;
}

/* ---- stand-in for the kernel: one thread, which spins while it "blocks" ---------------------------------
 * ---- 커널 대역이다. 스레드 하나가 "차단"된 동안 반복해서 확인한다. */
static volatile uint32_t notify_bits;
static uint32_t online, misuse, notify_ipsr;
static kw_thread_t the_thread;

uint32_t kw_irq_lock(void) { return kw_arm_primask_save(); }
void kw_irq_unlock(uint32_t key) { kw_arm_primask_set(key); }
uint32_t kw_spin_lock(kw_spinlock_t *l)
{
    uint32_t key = kw_arm_primask_save();

    misuse += l->locked;
    l->locked = 1;
    return key;
}
void kw_spin_unlock(kw_spinlock_t *l, uint32_t key) { l->locked = 0; kw_arm_primask_set(key); }
int kw_is_in_isr(void) { return kw_arm_ipsr_get() != 0u; }
uint32_t kw_cores_online(void) { return online; }
uint32_t kw_core_id(void) { return 0; }
kw_thread_t *kw_thread_self(void) { return &the_thread; }
kw_tick_t kw_tick_get(void) { return TIME_US / TICK_US; }
int kw_thread_sleep(uint32_t ticks) { kw_arch_busy_wait(ticks * TICK_US); return KW_OK; }
void kw_mutex_init(kw_mutex_t *m) { m->nest = 0; }
int kw_mutex_lock(kw_mutex_t *m, uint32_t timeout)
{
    (void)timeout;
    misuse += (uint32_t)kw_is_in_isr() + (m->nest != 0u);
    m->nest++;
    return KW_OK;
}
int kw_mutex_unlock(kw_mutex_t *m) { misuse += m->nest == 0u; m->nest--; return KW_OK; }
int kw_mutex_idle(kw_mutex_t *m) { return m->nest == 0u; }
int kw_thread_notify(kw_thread_t *t, uint32_t bits)
{
    misuse += t != &the_thread;
    notify_ipsr = kw_arm_ipsr_get();            /* who woke the thread / 스레드를 깨운 주체 */
    notify_bits |= bits;
    return KW_OK;
}
int kw_thread_notify_wait(uint32_t mask, uint32_t timeout, uint32_t *out)
{
    uint32_t got, key, t;

    misuse += (uint32_t)kw_is_in_isr() + kw_arm_primask_get();
    while (!(notify_bits & mask) && timeout-- != 0u)
        for (t = TIME_US; !(notify_bits & mask) && (uint32_t)(TIME_US - t) < TICK_US; ) {
        }
    key = kw_arm_primask_save();
    got = notify_bits & mask;
    notify_bits &= ~got;
    kw_arm_primask_set(key);
    if (out != NULL)
        *out = got;
    return got ? KW_OK : KW_ETIMEOUT;
}

/* ---- stand-in for the module loader: one module, the code at the start of the data RAM (start_irq.S) -----
 * ---- 모듈 로더 대역이다. 모듈 하나의 코드가 데이터 RAM 시작 위치에 있다(start_irq.S). */
extern const char module_start[], module_end[];
__attribute__((long_call)) int module_get(const struct kw_device *dev);
__attribute__((long_call)) void module_put(const struct kw_device *dev);

const void *kw_mod_base(const void *addr)
{
    return (const char *)addr >= module_start && (const char *)addr < module_end ? module_start : NULL;
}

/* ---- paths whose cycles test_drv_m0.py measures -----------------------------------------------------------
 * ---- test_drv_m0.py에서 사이클 수를 재는 경로 */
/* The device of a driver that does nothing: what is left of the time is the path to it. noipa: the compiler looks at no
 * function of the path from outside, as if each came from a file of its own.
 * 아무 일도 하지 않는 드라이버의 장치다. 남는 시간은 드라이버까지 가는 데 걸리는 시간이다. noipa를 써서 각 함수가 별도 파일에
 * 있듯 컴파일러가 경로상 함수를 외부에서 분석하지 못하게 한다. */
#define PATH __attribute__((noipa))
PATH static int nothing(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us)
{
    (void)dev; (void)ctrl; (void)timeout_us;
    return KW_OK;
}
static const struct kw_test_ops nothing_api = { .run = nothing };
static struct kw_devstate nothing_state = { .state = KW_DEV_READY };
static const struct kw_device nothing_dev = { &nothing_api, NULL, NULL, &nothing_state, NULL };

int path_direct(const struct kw_device *dev);
int path_class_call(const struct kw_device *dev);
int path_get(const struct kw_device *dev);
void path_put(const struct kw_device *dev);
int path_module_get(const struct kw_device *dev);
void path_module_put(const struct kw_device *dev);
PATH int path_direct(const struct kw_device *dev) { return nothing(dev, 0, 0); }        /* the driver without its table
     * 테이블을 제외한 드라이버 */
PATH int path_class_call(const struct kw_device *dev) { return kw_test_run(dev, 0, 0); }
PATH int path_get(const struct kw_device *dev) { return kw_dev_get(dev); }
PATH void path_put(const struct kw_device *dev) { kw_dev_put(dev); }
PATH int path_module_get(const struct kw_device *dev) { return module_get(dev); }
PATH void path_module_put(const struct kw_device *dev) { module_put(dev); }

/* ---- test ------------------------------------------------------------------------------------------------
 * ---- 테스트 */
static KW_DMA_BUF(buf, 64);

static uintptr_t base(void) { return ((const struct regtest_cfg *)kw_dev_rt0.cfg)->res.base; }
static uint32_t irqs(void) { return ((struct regtest_data *)kw_dev_rt0.data)->irqs; }

/* Transfers of the device, small registers, polls. Called in both contexts: *done operations are added to its count.
 * 장치 전송과 작은 레지스터, 폴링을 다룬다. 두 문맥에서 모두 호출하며 연산 횟수를 *done에 더한다. */
static int transfers(uint32_t *done)
{
    uint32_t bus = 0, i, sum = 0;

    MUST(kw_dma_map(buf + 1, 64, KW_DMA_FROM_DEVICE, &bus) == KW_EINVAL);      /* the driver takes its bounce buffer
         * 드라이버가 자체 바운스 버퍼를 쓴다. */
    MUST(kw_dma_map(buf, 64, KW_DMA_FROM_DEVICE, &bus) == KW_OK);
    kw_reg_write32(base() + RT_DMA_ADDR, bus);
    MUST(kw_test_run(&kw_dev_rt0, RT_CTRL_DMA_RX, 10000) == KW_OK);
    kw_dma_unmap(buf, 64, KW_DMA_FROM_DEVICE, bus);
    MUST(buf[0] == 0x40 && buf[63] == 0x7F);
    for (i = 0; i < 64; i++)
        sum += buf[i];
    MUST(kw_dma_map(buf, 64, KW_DMA_TO_DEVICE, &bus) == KW_OK);
    kw_reg_write32(base() + RT_DMA_ADDR, bus);
    MUST(kw_test_run(&kw_dev_rt0, RT_CTRL_DMA_TX, 10000) == KW_OK);
    kw_dma_unmap(buf, 64, KW_DMA_TO_DEVICE, bus);
    MUST(kw_reg_read32(base() + RT_SUM) == sum);
    /* time-out, then normal again
     * 시간 초과 뒤 다시 정상 동작한다. */
    KW_REG_FIELD_SET32(base() + RT_CTRL, RT_CTRL_DELAY, 200);
    MUST(kw_test_run(&kw_dev_rt0, 0, 1000) == KW_ETIMEOUT);
    KW_REG_FIELD_SET32(base() + RT_CTRL, RT_CTRL_DELAY, 3);
    MUST(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK);
    kw_reg_write16(base() + RT_CFG16, 0xBEEF);
    kw_reg_write8(base() + RT_CFG8, 0x5A);
    MUST(kw_reg_read16(base() + RT_CFG16) == 0xBEEF && kw_reg_read8(base() + RT_CFG8) == 0x5A);
    MUST(kw_reg_poll8(base() + RT_BUSY8, 1, 0, 100) == KW_OK && kw_reg_poll16(base() + RT_CFG16, 0xF, 0xE, 20) == KW_ETIMEOUT);
    *done += 3;
    return 0;
}

/* A bus master moves 12 words from memory into the 8-word FIFO of the device, paced by its request line.
 * 버스 마스터가 요청 라인에 맞춰 메모리의 12워드를 장치의 8워드 FIFO로 옮긴다. */
static int bus_master(int by_irq)
{
    uint32_t bus = 0, i, before = bm_irqs;

    for (i = 0; i < 48; i++)
        buf[i] = (uint8_t)(i * 5u);
    MUST(kw_dma_map(buf, 64, KW_DMA_TO_DEVICE, &bus) == KW_OK);
    kw_reg_write32(KW_DT_BM0_REG_BASE + BM_SRC, bus);
    kw_reg_write32(KW_DT_BM0_REG_BASE + BM_DST, base() + RT_DATA);
    kw_reg_write32(KW_DT_BM0_REG_BASE + BM_COUNT, 12);
    kw_reg_write32(KW_DT_BM0_REG_BASE + BM_CTRL, BM_CTRL_SRC_INC | BM_CTRL_USE_REQ | (12u << 8) | BM_CTRL_START);
    MUST(kw_reg_poll32(KW_DT_BM0_REG_BASE + BM_COUNT, 0xFFFFFFFFu, 4, 2000) == KW_OK);     /* it stops: the FIFO is full
         * FIFO가 가득 차서 멈춘다. */
    for (i = 0; i < 12; i++) {
        kw_reg_read_rep32(base() + RT_DATA, buf + 48, 1);
        MUST(buf[48] == buf[4u * i] && buf[51] == buf[4u * i + 3u]);
        kw_drv_udelay(100);                     /* the bus master works in steps of virtual time
                                                 * 버스 마스터는 가상 시간 단위로 동작한다. */
    }
    if (by_irq) {
        for (i = 0; i < 2000 && bm_irqs == before; i++)
            kw_drv_udelay(1);
        MUST(bm_irqs == before + 1u);
    } else {
        MUST(kw_reg_poll32(KW_DT_BM0_REG_BASE + BM_STATUS, BM_STATUS_DONE, BM_STATUS_DONE, 2000) == KW_OK && bm_irqs == before);
        kw_reg_write32(KW_DT_BM0_REG_BASE + BM_STATUS, BM_STATUS_DONE);
    }
    kw_dma_unmap(buf, 64, KW_DMA_TO_DEVICE, bus);
    return 0;
}

/* References: this image is the firmware, module_get() and module_put() are code outside of it, which end in a jump to the
 * driver core: it is told who takes the reference and does not look at the return address.
 * 참조를 검사한다. 이 이미지는 펌웨어다. 이미지 밖에 있는 module_get()과 module_put()은 드라이버 코어로 점프하면서 끝난다.
 * 참조를 얻는 주체를 드라이버 코어에 알려 주므로 반환 주소를 확인하지 않는다. */
static int references(void)
{
    uint32_t i;

    MUST(kw_dev_get(&kw_dev_rt0) == KW_OK && kw_dev_rt0.state->refs == 1);
    module_put(&kw_dev_rt0);                    /* not its reference / 자기 참조가 아니다. */
    MUST(kw_dev_rt0.state->refs == 1 && kw_dev_purge((uintptr_t)module_start, (uintptr_t)module_end) == 0u);
    MUST(module_get(&kw_dev_rt0) == KW_OK && kw_dev_rt0.state->refs == 2);
    module_put(&kw_dev_rt0);
    MUST(kw_dev_rt0.state->refs == 1);
    for (i = 0; i < 8u; i++)
        MUST(module_get(&kw_dev_rt0) == KW_OK);
    MUST(module_get(&kw_dev_rt0) == KW_ENOMEM && kw_dev_rt0.state->refs == 9);
    MUST(kw_dev_purge((uintptr_t)module_start, (uintptr_t)module_end) == 8u && kw_dev_rt0.state->refs == 1);
    MUST(kw_dev_cb_purge((uintptr_t)module_start, (uintptr_t)module_end) == 0u);
    return 0;                                   /* the reference of the firmware is kept / 펌웨어의 참조는 유지된다. */
}

int test_main(void)
{
    uint32_t words[2] = { 0x11223344u, 0xAABBCCDDu }, back[2] = { 0, 0 }, runs = 0;
    int r;

    /* boot context: interrupts masked, the scheduler does not run: everything is polled
     * 부트 문맥이다. 인터럽트가 마스킹돼 있고 스케줄러가 동작하지 않아 모두 폴링한다. */
    kw_arm_irq_disable();
    MUST(kw_dev_init(0) == 0 && kw_dev_is_ready(&kw_dev_rt0));
    MUST((NVIC_ISER & (1u << KW_DT_RT0_IRQ)) != 0u);                            /* its line is on, but masked by the CPU
         * 라인은 켜져 있지만 CPU가 마스킹했다. */
    MUST(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK && irqs() == ++runs && notify_ipsr == 0u);
    if ((r = transfers(&runs)) != 0 || (r = bus_master(0)) != 0)
        return r;
    MUST(irqs() == runs && notify_ipsr == 0u && kw_arm_primask_get() == 1u);
    NVIC_ICPR = 1u << KW_DT_BM0_IRQ;            /* the polled transfer has pended the line of the bus master
                                                 * 폴링 전송으로 버스 마스터의 라인이 대기 상태가 됐다. */
    online = 1;
    kw_arm_irq_enable();                        /* the pending bit of the polled operations is served as "no work"
                                                 * 폴링 연산의 대기 비트는 "할 일 없음"으로 처리한다. */
    MUST(kw_dev_init(1) == 0 && kw_irq_spurious == 0u && irqs() == runs);

    /* thread context: the handler runs from the vector of its line and wakes the thread
     * 스레드 문맥이다. 핸들러가 해당 라인의 벡터에서 실행돼 스레드를 깨운다. */
    MUST(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK && irqs() == ++runs);
    MUST(notify_ipsr == 16u + KW_DT_RT0_IRQ && kw_drv_irq_missed == 0u);        /* test_drv_m0.py: the wrong wire is seen here */
    if ((r = transfers(&runs)) != 0)
        return r;
    MUST(irqs() == runs && kw_drv_irq_missed == 0u);
    /* a line of hardware without a driver: the hook of the SoC serves it
     * 드라이버가 없는 하드웨어의 라인은 SoC 훅이 처리한다. */
    MUST(kw_arch_irq_enable(KW_DT_BM0_IRQ, KW_DT_BM0_IRQ_PRIO) == KW_OK);
    if ((r = bus_master(1)) != 0)
        return r;
    MUST(kw_irq_spurious == 0u && (NVIC_ISER & (1u << KW_DT_BM0_IRQ)) != 0u);

    /* more operations of the class; references of the firmware and of a module
     * 클래스의 추가 연산과 펌웨어 및 모듈의 참조 */
    MUST(kw_test_put(&kw_dev_rt0, words, 2) == KW_OK && kw_test_get(&kw_dev_rt0, back, 2) == KW_OK);
    MUST(back[0] == words[0] && back[1] == words[1] && kw_test_put(&nothing_dev, words, 1) == KW_ENOTSUP);
    if ((r = references()) != 0)
        return r;

    /* the line masked behind the driver's back: slow, counted, correct
     * 드라이버 모르게 라인을 마스킹했다. 느리지만 횟수에 반영되고 정확하게 동작한다. */
    kw_arch_irq_disable(KW_DT_RT0_IRQ);
    MUST(kw_test_run(&kw_dev_rt0, 0, 3000) == KW_OK && kw_drv_irq_missed == 1u);
    MUST(kw_arch_irq_enable(KW_DT_RT0_IRQ, kw_irq_prio[KW_DT_RT0_IRQ]) == KW_OK);
    MUST(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK && kw_drv_irq_missed == 1u);

    /* suspend and resume with a reference held
     * 참조를 유지한 채 일시 중단하고 재개한다. */
    MUST(kw_pm_suspend() == KW_OK && kw_dev_state(&kw_dev_rt0) == KW_DEV_SUSPENDED);
    MUST(kw_test_get(&kw_dev_rt0, back, 2) == KW_ENODEV && kw_test_run(&kw_dev_rt0, 0, 1000) == KW_ENODEV);
    MUST(kw_dev_get(&kw_dev_rt0) == KW_ENODEV);
    MUST((NVIC_ISER & (1u << KW_DT_RT0_IRQ)) == 0u);                            /* its line is off / 해당 라인이 꺼져 있다. */
    MUST(kw_pm_resume() == 0 && (NVIC_ISER & (1u << KW_DT_RT0_IRQ)) != 0u);
    MUST(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK && kw_drv_irq_missed == 1u);
    kw_dev_put(&kw_dev_rt0);
    MUST(kw_dev_rt0.state->refs == 0);
    /* Only the direct and class dispatch measurements need the no-op driver.
     * References must reject it, even from a module. Measure those on the registered device.
     * 직접 호출과 클래스 호출만 빈 드라이버로 측정한다. 모듈을 포함해 미등록 장치의
     * 참조는 거부해야 한다. 참조 비용은 실제 등록 장치에서 측정한다. */
    MUST(path_direct(&nothing_dev) == KW_OK && path_class_call(&nothing_dev) == KW_OK);
    MUST(kw_dev_get(&nothing_dev) == KW_EINVAL && module_get(&nothing_dev) == KW_EINVAL);
    nothing_state.refs = 1;
    kw_dev_put(&nothing_dev);
    MUST(nothing_state.refs == 1);
    MUST(path_get(&kw_dev_rt0) == KW_OK && kw_dev_rt0.state->refs == 1);
    path_put(&kw_dev_rt0);
    MUST(kw_dev_rt0.state->refs == 0);
    MUST(path_module_get(&kw_dev_rt0) == KW_OK && kw_dev_rt0.state->refs == 1);
    path_module_put(&kw_dev_rt0);
    MUST(kw_dev_rt0.state->refs == 0 && kw_dev_purge((uintptr_t)module_start, (uintptr_t)module_end) == 0u);

    /* an interrupt that nobody handles: counted, its line off
     * 아무도 처리하지 않는 인터럽트는 횟수를 세고 라인을 끈다. */
    MUST(kw_arch_irq_enable(FREE_LINE, 3) == KW_OK);
    NVIC_ISPR = 1u << FREE_LINE;
    MUST(kw_irq_spurious == 1u && kw_irq_spurious_line == FREE_LINE && (NVIC_ISER & (1u << FREE_LINE)) == 0u);
    MUST(misuse == 0u);
    return 0;
}

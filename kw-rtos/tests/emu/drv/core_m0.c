/* Program for the instruction simulator, compiled for the Cortex-M0 and the Cortex-M3: driver core, waits, DMA mapping and
 * the synthetic driver as real machine code, with interrupts through the vector table and the NVIC, against the C models of tests/models.
 * The two stand-ins below are what the architecture layer and the kernel give an image; the rest is the test.
 * test_main() returns 0, or the number of the line whose check failed. */
#include <kw/kw.h>
#include <kw/arch/arm/sysreg.h>
#include <kw/dma_map.h>
#include <kw/kw_module.h>               /* kw_mod_base() */
#include <kw/drv_arch.h>
#include "devicetree_generated.h"
#include "busmaster_model.h"            /* the registers of the bus master */
#include "regtest.h"

#define MUST(c) do { if (!(c)) return __LINE__; } while (0)

#define TIME_US   (*(volatile uint32_t *)0x40002000u)   /* virtual microseconds, a register of the test bench */
#define NVIC_ISER (*(volatile uint32_t *)0xE000E100u)
#define NVIC_ICER (*(volatile uint32_t *)0xE000E180u)
#define NVIC_ISPR (*(volatile uint32_t *)0xE000E200u)
#define NVIC_ICPR (*(volatile uint32_t *)0xE000E280u)
#define NVIC_IPR(n) (*(volatile uint32_t *)(0xE000E400u + 4u * (n)))
#define TICK_US   (1000000u / KW_CFG_TICK_HZ)
#define FREE_LINE 9u                    /* a line that the devicetree gives to nobody */

int test_main(void);
void irq_entry(void);

/* ---- stand-in for the architecture layer (one core) --------------------------------------------------- */
int kw_arch_irq_enable(uint32_t line, uint32_t prio)
{
    uint32_t shift = (line & 3u) * 8u + 6u;     /* 2 priority bits, bits 7:6 of each byte; words only */

    if (line >= KW_DT_IRQ_LINES || prio >= KW_DT_IRQ_PRIO_LEVELS)
        return KW_EINVAL;
    NVIC_IPR(line / 4u) = (NVIC_IPR(line / 4u) & ~(3u << shift)) | (prio << shift);
    NVIC_ISER = 1u << line;
    return KW_OK;
}
void kw_arch_irq_disable(uint32_t line) { if (line < KW_DT_IRQ_LINES) NVIC_ICER = 1u << line; }
void kw_arch_irq_sync(uint32_t line) { (void)line; }
void kw_arch_irq_pend(uint32_t line) { (void)line; }                /* no driver of this image asks for it */
void kw_arch_busy_wait(uint32_t us)
{
    uint32_t t = TIME_US;

    while ((uint32_t)(TIME_US - t) < us) {
    }
}
void irq_entry(void) { kw_irq_dispatch(kw_arm_ipsr_get() - 16u); }      /* IPSR = 16 + line */

/* The SoC's hook: the bus master has a line and no driver. */
static volatile uint32_t bm_irqs;
int kw_soc_irq(uint32_t line)
{
    uint32_t st;

    if (line != KW_DT_BM0_IRQ)
        return 0;
    st = kw_reg_read32(KW_DT_BM0_REG_BASE + BM_STATUS);
    if (st != 0u) {                     /* 0: the controller has remembered a cause that is served already */
        kw_reg_write32(KW_DT_BM0_REG_BASE + BM_STATUS, st);
        bm_irqs++;
    }
    return 1;
}

/* ---- stand-in for the kernel: one thread, which spins while it "blocks" --------------------------------- */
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
    notify_ipsr = kw_arm_ipsr_get();            /* who woke the thread */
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

/* ---- stand-in for the module loader: one module, the code at the start of the data RAM (start_irq.S) ----- */
extern const char module_start[], module_end[];
__attribute__((long_call)) int module_get(const struct kw_device *dev);
__attribute__((long_call)) void module_put(const struct kw_device *dev);

const void *kw_mod_base(const void *addr)
{
    return (const char *)addr >= module_start && (const char *)addr < module_end ? module_start : NULL;
}

/* ---- paths whose cycles test_drv_m0.py measures ----------------------------------------------------------- */
/* The device of a driver that does nothing: what is left of the time is the path to it. noipa: the compiler looks at no
 * function of the path from outside, as if each came from a file of its own. */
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
PATH int path_direct(const struct kw_device *dev) { return nothing(dev, 0, 0); }        /* the driver without its table */
PATH int path_class_call(const struct kw_device *dev) { return kw_test_run(dev, 0, 0); }
PATH int path_get(const struct kw_device *dev) { return kw_dev_get(dev); }
PATH void path_put(const struct kw_device *dev) { kw_dev_put(dev); }
PATH int path_module_get(const struct kw_device *dev) { return module_get(dev); }
PATH void path_module_put(const struct kw_device *dev) { module_put(dev); }

/* ---- test ------------------------------------------------------------------------------------------------ */
static KW_DMA_BUF(buf, 64);

static uintptr_t base(void) { return ((const struct regtest_cfg *)kw_dev_rt0.cfg)->res.base; }
static uint32_t irqs(void) { return ((struct regtest_data *)kw_dev_rt0.data)->irqs; }

/* Transfers of the device, small registers, polls. Called in both contexts: *done operations are added to its count. */
static int transfers(uint32_t *done)
{
    uint32_t bus = 0, i, sum = 0;

    MUST(kw_dma_map(buf + 1, 64, KW_DMA_FROM_DEVICE, &bus) == KW_EINVAL);      /* the driver takes its bounce buffer */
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
    /* time-out, then normal again */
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

/* A bus master moves 12 words from memory into the 8-word FIFO of the device, paced by its request line. */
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
    MUST(kw_reg_poll32(KW_DT_BM0_REG_BASE + BM_COUNT, 0xFFFFFFFFu, 4, 2000) == KW_OK);     /* it stops: the FIFO is full */
    for (i = 0; i < 12; i++) {
        kw_reg_read_rep32(base() + RT_DATA, buf + 48, 1);
        MUST(buf[48] == buf[4u * i] && buf[51] == buf[4u * i + 3u]);
        kw_drv_udelay(100);                     /* the bus master works in steps of virtual time */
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
 * driver core: it is told who takes the reference and does not look at the return address. */
static int references(void)
{
    uint32_t i;

    MUST(kw_dev_get(&kw_dev_rt0) == KW_OK && kw_dev_rt0.state->refs == 1);
    module_put(&kw_dev_rt0);                    /* not its reference */
    MUST(kw_dev_rt0.state->refs == 1 && kw_dev_purge((uintptr_t)module_start, (uintptr_t)module_end) == 0u);
    MUST(module_get(&kw_dev_rt0) == KW_OK && kw_dev_rt0.state->refs == 2);
    module_put(&kw_dev_rt0);
    MUST(kw_dev_rt0.state->refs == 1);
    for (i = 0; i < 8u; i++)
        MUST(module_get(&kw_dev_rt0) == KW_OK);
    MUST(module_get(&kw_dev_rt0) == KW_ENOMEM && kw_dev_rt0.state->refs == 9);
    MUST(kw_dev_purge((uintptr_t)module_start, (uintptr_t)module_end) == 8u && kw_dev_rt0.state->refs == 1);
    MUST(kw_dev_cb_purge((uintptr_t)module_start, (uintptr_t)module_end) == 0u);
    return 0;                                   /* the reference of the firmware is kept */
}

int test_main(void)
{
    uint32_t words[2] = { 0x11223344u, 0xAABBCCDDu }, back[2] = { 0, 0 }, runs = 0;
    int r;

    /* boot context: interrupts masked, the scheduler does not run: everything is polled */
    kw_arm_irq_disable();
    MUST(kw_dev_init(0) == 0 && kw_dev_is_ready(&kw_dev_rt0));
    MUST((NVIC_ISER & (1u << KW_DT_RT0_IRQ)) != 0u);                            /* its line is on, but masked by the CPU */
    MUST(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK && irqs() == ++runs && notify_ipsr == 0u);
    if ((r = transfers(&runs)) != 0 || (r = bus_master(0)) != 0)
        return r;
    MUST(irqs() == runs && notify_ipsr == 0u && kw_arm_primask_get() == 1u);
    NVIC_ICPR = 1u << KW_DT_BM0_IRQ;            /* the polled transfer has pended the line of the bus master */
    online = 1;
    kw_arm_irq_enable();                        /* the pending bit of the polled operations is served as "no work" */
    MUST(kw_dev_init(1) == 0 && kw_irq_spurious == 0u && irqs() == runs);

    /* thread context: the handler runs from the vector of its line and wakes the thread */
    MUST(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK && irqs() == ++runs);
    MUST(notify_ipsr == 16u + KW_DT_RT0_IRQ && kw_drv_irq_missed == 0u);        /* test_drv_m0.py: the wrong wire is seen here */
    if ((r = transfers(&runs)) != 0)
        return r;
    MUST(irqs() == runs && kw_drv_irq_missed == 0u);
    /* a line of hardware without a driver: the hook of the SoC serves it */
    MUST(kw_arch_irq_enable(KW_DT_BM0_IRQ, KW_DT_BM0_IRQ_PRIO) == KW_OK);
    if ((r = bus_master(1)) != 0)
        return r;
    MUST(kw_irq_spurious == 0u && (NVIC_ISER & (1u << KW_DT_BM0_IRQ)) != 0u);

    /* more operations of the class; references of the firmware and of a module */
    MUST(kw_test_put(&kw_dev_rt0, words, 2) == KW_OK && kw_test_get(&kw_dev_rt0, back, 2) == KW_OK);
    MUST(back[0] == words[0] && back[1] == words[1] && kw_test_put(&nothing_dev, words, 1) == KW_ENOTSUP);
    if ((r = references()) != 0)
        return r;

    /* the line masked behind the driver's back: slow, counted, correct */
    kw_arch_irq_disable(KW_DT_RT0_IRQ);
    MUST(kw_test_run(&kw_dev_rt0, 0, 3000) == KW_OK && kw_drv_irq_missed == 1u);
    MUST(kw_arch_irq_enable(KW_DT_RT0_IRQ, kw_irq_prio[KW_DT_RT0_IRQ]) == KW_OK);
    MUST(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK && kw_drv_irq_missed == 1u);

    /* suspend and resume with a reference held */
    MUST(kw_pm_suspend() == KW_OK && kw_dev_state(&kw_dev_rt0) == KW_DEV_SUSPENDED);
    MUST(kw_test_get(&kw_dev_rt0, back, 2) == KW_ENODEV && kw_test_run(&kw_dev_rt0, 0, 1000) == KW_ENODEV);
    MUST(kw_dev_get(&kw_dev_rt0) == KW_ENODEV);
    MUST((NVIC_ISER & (1u << KW_DT_RT0_IRQ)) == 0u);                            /* its line is off */
    MUST(kw_pm_resume() == 0 && (NVIC_ISER & (1u << KW_DT_RT0_IRQ)) != 0u);
    MUST(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK && kw_drv_irq_missed == 1u);
    kw_dev_put(&kw_dev_rt0);
    MUST(kw_dev_rt0.state->refs == 0);
    MUST(path_direct(&nothing_dev) == KW_OK && path_class_call(&nothing_dev) == KW_OK && path_get(&nothing_dev) == KW_OK);
    path_put(&nothing_dev);
    MUST(nothing_state.refs == 0);
    MUST(path_module_get(&nothing_dev) == KW_OK && nothing_state.refs == 1);
    path_module_put(&nothing_dev);
    MUST(nothing_state.refs == 0 && kw_dev_purge((uintptr_t)module_start, (uintptr_t)module_end) == 0u);

    /* an interrupt that nobody handles: counted, its line off */
    MUST(kw_arch_irq_enable(FREE_LINE, 3) == KW_OK);
    NVIC_ISPR = 1u << FREE_LINE;
    MUST(kw_irq_spurious == 1u && kw_irq_spurious_line == FREE_LINE && (NVIC_ISER & (1u << FREE_LINE)) == 0u);
    MUST(misuse == 0u);
    return 0;
}

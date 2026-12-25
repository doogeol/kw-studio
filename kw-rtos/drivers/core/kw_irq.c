/* kw-rtos driver core: interrupt lines of the devices and their dispatch. */
#include "devicetree_generated.h"
#include <kw/drv_arch.h>
#include "kw_core.h"
#if KW_CFG_TRIG && KW_CFG_TRIG_SOFT
#include <kw/kw_trig.h>
#endif

#if KW_CFG_DRIVER_MODEL

/* The handler stack holds the handlers of the kernel and of one priority level of device lines (184 B). A line of another
 * level preempts, so each further level needs its own 184 B and an exception frame of 32 B, 104 B with the FPU. With the
 * time of the kernel from a device ("kw,system-timer") a handler of that device nests, too. Not on RISC-V, where handlers do
 * not nest, and not on the host.
 * The line of the soft stage of the triggers (kw/kw_trig.h) is a level like others: KW_DT_IRQ_DEV_LEVELS counts it.
 * Measured by tests/emu/kernel/run_stack.py, whose limits are these numbers: 424 B on a Cortex-M3 and 460 B on a Cortex-M0
 * for the kernel on two cores with one level, 128 and 176 B for a line that calls the kernel four times.
 * With the time from a device tests/emu/kernel/run_systimer.py finds 328 B in the handler of the timer on two cores of a
 * Cortex-M0; with a line of 184 B and its frame on top 548 B, and 64 B to spare. An estimate still: the FPU. */
#if defined(__arm__) && !KW_CFG_SIM_BUS
#ifdef KW_DT_SYSTEM_TIMER
#define IRQ_STACK_BASE 640u
#else
#define IRQ_STACK_BASE 512u
#endif
#define IRQ_STACK_LEVEL (KW_CFG_FPU ? 288u : 216u)
#if KW_CFG_HANDLER_STACK_SIZE < IRQ_STACK_BASE + IRQ_STACK_LEVEL * (KW_DT_IRQ_DEV_LEVELS > 1 ? KW_DT_IRQ_DEV_LEVELS - 1 : 0)
#error "handler stack: 512 B (640 with kw,system-timer) hold one priority level of device lines; every further level needs 216 B (288 with the FPU): give the lines one priority or raise KW_CFG_HANDLER_STACK_SIZE"
#endif
#endif

uint32_t kw_irq_spurious;
uint16_t kw_irq_spurious_line;

#if KW_DT_NUM_IRQS > 0 && KW_DT_NUM_DEVICES > 0
/* Per line: consecutive interrupts whose handler found nothing to do. The dispatch of the line
 * counts, on the one core that takes device interrupts; the count is set back only while the
 * line is off. */
static uint8_t idle_count[KW_DT_NUM_IRQS];
#endif

#if KW_DT_NUM_DEVICES > 0
static void irq_flag(const struct kw_device *dev, uint32_t on)
{
    uint32_t key = kw_spin_lock(&kw_core_lock);

    dev->state->flags = (uint8_t)((dev->state->flags & ~KW_DEV_F_IRQ) | on);
    kw_spin_unlock(&kw_core_lock, key);
}

/* what: 0 disable, 1 enable, 2 wait for running handlers, 3 only count. Returns
 * the number of lines of the device, or the first error of an enable. */
static int irq_lines(const struct kw_device *dev, uint32_t what)
{
    int n = 0;
#if KW_DT_NUM_IRQS > 0
    uint32_t line;

    for (line = 0; line < KW_DT_NUM_IRQS; line++) {
        int e = KW_OK;

        if (kw_irq_devs[line] != dev)
            continue;
        if (what == 1u) {
            /* What was polled in probe() or resume() may still be pending at the controller: one empty
             * run for each time the line goes on, which must not add up over many suspends. */
            idle_count[line] = 0;
            e = kw_arch_irq_enable(line, kw_irq_prio[line]);
        } else if (what == 0u) {
            kw_arch_irq_disable(line);
        } else if (what == 2u) {
            kw_arch_irq_sync(line);
        }
        if (n >= 0)
            n = e < 0 ? e : n + 1;
    }
#else
    (void)dev; (void)what;
#endif
    return n;
}

int kw_core_has_lines(const struct kw_device *dev) { return irq_lines(dev, 3u) != 0; }

void kw_core_lines_off(const struct kw_device *dev)
{
    if (!(dev->state->flags & KW_DEV_F_IRQ))
        return;
    (void)irq_lines(dev, 0u);
    (void)irq_lines(dev, 2u);
    irq_flag(dev, 0u);
}

void kw_core_line_pend(const struct kw_device *dev)
{
#if KW_DT_NUM_IRQS > 0
    uint32_t line;

    for (line = 0; line < KW_DT_NUM_IRQS; line++) {
        if (kw_irq_devs[line] == dev) {
            kw_arch_irq_pend(line);
            return;
        }
    }
#endif
    (void)dev;
}

int kw_core_lines_on(const struct kw_device *dev)
{
    int n;

    irq_flag(dev, KW_DEV_F_IRQ);    /* first: while the flag is clear a wait polls the handler itself */
    n = irq_lines(dev, 1u);
    if (n > 0)
        return KW_OK;
    kw_core_lines_off(dev);         /* the device has no line, or one was refused */
    return n;
}
#endif

void kw_irq_dispatch(uint32_t line)
{
#if KW_DT_NUM_IRQS > 0 && KW_DT_NUM_DEVICES > 0
    if (line < KW_DT_NUM_IRQS) {
        const struct kw_device *dev = kw_irq_devs[line];

        if (dev != NULL) {          /* a line is on only between a successful probe and the unbind: drv and isr are set */
            if (dev->drv->isr(dev) != 0) {
                idle_count[line] = 0;
                return;
            }
            if (++idle_count[line] < KW_IRQ_IDLE_LIMIT)
                return;             /* once in a while is normal: the cause was served before */
            idle_count[line] = 0;
        }
    }
#endif
#if KW_CFG_TRIG && KW_CFG_TRIG_SOFT
    if (line == KW_DT_TRIG_SOFT_IRQ) {
        kw_trig_soft_run();
        return;
    }
#endif
#if KW_DT_NUM_HW_IRQS > 0
    if (kw_soc_irq(line) != 0)      /* hardware without a driver ("driver": null) that has a line */
        return;
#endif
    kw_irq_spurious++;
    kw_irq_spurious_line = (uint16_t)line;
    kw_arch_irq_disable(line);      /* a line nobody serves must not fire for ever */
}

#endif /* KW_CFG_DRIVER_MODEL */

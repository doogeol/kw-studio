/* kw-rtos: what the driver core and kw/drv_os.h need from the architecture layer, besides kw/kw_arch.h, whose
 * prototypes of these functions are the same. Implementations: arch/arm, arch/riscv; on the host the simulated bus of
 * arch/sim. Drivers do not call them: the driver core switches the lines, and a delay is kw_drv_udelay(). */
#ifndef KW_DRV_ARCH_H
#define KW_DRV_ARCH_H

#include <stdint.h>

/* Enables external interrupt `line` with priority `prio`: a level as in the devicetree, 0 = most urgent ..
 * KW_DT_IRQ_PRIO_LEVELS - 1. On return it is enabled on core KW_CFG_IRQ_CORE, whichever core called. KW_OK, or
 * KW_EINVAL: no such line, the line of the inter-processor interrupt, a priority that cannot be represented, or on Arm with
 * several cores one that is less urgent than the inter-processor interrupt.
 * Thread or boot. */
int  kw_arch_irq_enable(uint32_t line, uint32_t prio);
/* Masks the line and does not wait. In effect on return when called on the interrupt core, from another core at the
 * latest when kw_arch_irq_sync() returns. Any context. */
void kw_arch_irq_disable(uint32_t line);
/* After kw_arch_irq_disable(line): returns when the line is masked and no handler of it runs on any core. Thread or
 * boot. */
void kw_arch_irq_sync(uint32_t line);
/* Asks for one run of the handler of `line`, as if the device had raised a request: at once, or when the line is on and
 * nothing masks it. It does not wait, and calls made before the handler has started count as one. Nothing for a line that
 * does not exist or that is the inter-processor interrupt. Without effect on RISC-V, whose PLIC has no such request. Any
 * context, also with interrupts masked and a lock held. */
void kw_arch_irq_pend(uint32_t line);
/* Spins for AT LEAST `us` microseconds. `us` times the core clock in MHz must fit 32 bits. Any context, also masked and before kw_kernel_init(). */
void kw_arch_busy_wait(uint32_t us);

/* Hook of the SoC code, needed only when the devicetree gives a line to hardware without a driver
 * (KW_DT_NUM_HW_IRQS > 0). kw_irq_dispatch() calls it for a line that no device handler served: interrupt, on the
 * interrupt core. Returns 1: it was a line of the hook and is served. 0: not its line, which is then masked and counted.
 * The SoC code enables its lines itself with kw_arch_irq_enable(KW_DT_<LABEL>_IRQ, KW_DT_<LABEL>_IRQ_PRIO). */
int kw_soc_irq(uint32_t line);

#endif /* KW_DRV_ARCH_H */

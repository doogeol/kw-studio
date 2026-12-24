/* kw-rtos, RV32: device interrupt lines through a PLIC (RISC-V PLIC specification 1.0.0), all taken by core
 * KW_CFG_IRQ_CORE. Line n is source n. The levels of the devicetree, 0 = most urgent, become the priorities
 * KW_DT_IRQ_PRIO_LEVELS .. 1: priority 0 means "never" to a PLIC. Never compiled for the target: a compiler front end has
 * checked it. */
#include "kw_internal.h"

#define RV_REG(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#define PLIC_PRIO(id)        RV_REG(KW_SOC_PLIC_BASE + 4u * (id))
#define PLIC_ENABLE(ctx, id) RV_REG(KW_SOC_PLIC_BASE + 0x2000u + 0x80u * (ctx) + 4u * ((id) / 32u))
#define PLIC_THRESHOLD(ctx)  RV_REG(KW_SOC_PLIC_BASE + 0x200000u + 0x1000u * (ctx))
#define PLIC_CLAIM(ctx)      RV_REG(KW_SOC_PLIC_BASE + 0x200004u + 0x1000u * (ctx))

/* Without the driver core nobody serves a device line: it is masked and stays off. */
__attribute__((weak)) void kw_irq_dispatch(uint32_t line) { kw_arch_irq_disable(line); }

void kw_rv_plic_init(uint32_t core)
{
    PLIC_THRESHOLD(kw_soc_plic_context(core)) = 0u;             /* every priority but 0 passes */
}

#if KW_ARCH_NUM_IRQS
static kw_spinlock_t plic_lock;         /* the enable words are read, changed and written, from any core */

static void set_enable(uint32_t line, int on)
{
    kw_key_t key = kw_spin_lock(&plic_lock);
    volatile uint32_t *en = &PLIC_ENABLE(kw_soc_plic_context(KW_CFG_IRQ_CORE), line);
    uint32_t bit = 1u << (line % 32u);

    *en = on ? *en | bit : *en & ~bit;
    kw_arch_mb();
    kw_spin_unlock(&plic_lock, key);
}

int kw_arch_irq_enable(uint32_t line, uint32_t prio)
{
    if (line == 0u || line >= KW_ARCH_NUM_IRQS || prio >= KW_DT_IRQ_PRIO_LEVELS)
        return KW_EINVAL;
#if KW_CFG_IRQ_CORE != 0
    if (!kw_cores_online())
        return KW_EINVAL;               /* boot context runs on core 0: too early for another core */
#endif
    PLIC_PRIO(line) = KW_DT_IRQ_PRIO_LEVELS - prio;
    set_enable(line, 1);
    return KW_OK;
}

void kw_arch_irq_disable(uint32_t line)
{
    if (line != 0u && line < KW_ARCH_NUM_IRQS)
        set_enable(line, 0);
}

void kw_rv_plic_isr(uint32_t core)
{
    uint32_t ctx = kw_soc_plic_context(core), id;

    while ((id = PLIC_CLAIM(ctx)) != 0u) {                      /* 0: nothing is pending any more */
        volatile uint32_t *en = &PLIC_ENABLE(ctx, id);
        uint32_t v;
        kw_key_t key;

        kw_irq_dispatch(id);
        key = kw_spin_lock(&plic_lock);
        v = *en;                                                /* the handler may have masked its line: the PLIC would */
        *en = v | 1u << (id % 32u);                             /* ignore the completion, and the line would stay silent */
        PLIC_CLAIM(ctx) = id;                                   /* for ever. Nothing is taken meanwhile: MIE is 0 */
        *en = v;
        kw_spin_unlock(&plic_lock, key);
    }
}
#else
int kw_arch_irq_enable(uint32_t line, uint32_t prio) { (void)line; (void)prio; return KW_EINVAL; }
void kw_arch_irq_disable(uint32_t line) { (void)line; }
void kw_rv_plic_isr(uint32_t core) { (void)core; }              /* no line is ever enabled */
#endif

#if KW_CFG_NUM_CORES == 1
void kw_arch_irq_sync(uint32_t line) { (void)line; }            /* a thread or boot code runs: no handler does */
#else
static void nothing(void *arg) { (void)arg; }

/* Handlers do not nest: the interrupt core serves the call after the handler that it may be in. */
void kw_arch_irq_sync(uint32_t line)
{
    kw_key_t key = kw_arch_irq_save();
    int here = kw_arch_core_id() == KW_CFG_IRQ_CORE;            /* a thread runs here: no handler does */

    (void)line;
    kw_arch_irq_restore(key);
    if (!here && kw_cores_online())                             /* boot context: no line is on there */
        (void)kw_smp_call(1u << KW_CFG_IRQ_CORE, nothing, NULL);
}
#endif

void kw_arch_irq_pend(uint32_t line) { (void)line; }            /* the PLIC takes requests from the devices only */

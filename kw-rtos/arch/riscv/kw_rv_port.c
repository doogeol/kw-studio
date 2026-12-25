/* kw-rtos, RV32 machine mode: first context of a thread, start of a core, trap dispatcher, CLINT timer, idle, time.
 * Never compiled for the target: a compiler front end has checked it. */
#include <stddef.h>
#include "kw_internal.h"
#if KW_CFG_LOG_LEVEL > 0 && KW_CFG_TICKLESS
#include <kw/log.h>
#endif

#define RV_REG(addr) (*(volatile uint32_t *)(uintptr_t)(addr))

struct kw_rv_hart kw_rv_harts[KW_CFG_NUM_CORES];
_Static_assert(offsetof(struct kw_rv_hart, istack_top) == KW_RV_H_ISTACK && offsetof(struct kw_rv_hart, scratch) == KW_RV_H_SCRATCH &&
               offsetof(struct kw_rv_hart, core) == KW_RV_H_CORE && offsetof(struct kw_rv_hart, nest) == KW_RV_H_NEST &&
               offsetof(struct kw_rv_hart, pend) == KW_RV_H_PEND && sizeof(struct kw_rv_hart) == KW_RV_HART_SIZE,
               "the assembly files know the record by the offsets in kw_arch_cpu.h");

KW_NOINIT __attribute__((aligned(16))) static uint8_t istack[KW_CFG_NUM_CORES][KW_CFG_IDLE_STACK_SIZE + KW_IDLE_STACK_LOG];

static void thread_return_trap(void)
{
    kw_fatal_hook(2, NULL);
    for (;;) { }
}

void *kw_arch_stack_init(kw_thread_t *t, void *stack_top)
{
    uint32_t *f = (uint32_t *)(((uintptr_t)stack_top & ~(uintptr_t)15u) - KW_RV_FRAME);
    uint32_t i;

    for (i = 0; i < KW_RV_FRAME / 4u; i++)
        f[i] = 0;
    f[KW_RV_F_RA / 4] = (uint32_t)(uintptr_t)thread_return_trap;
    f[KW_RV_F_A0 / 4] = (uint32_t)(uintptr_t)t;
    f[KW_RV_F_MEPC / 4] = (uint32_t)(uintptr_t)kw_thread_trampoline;
    f[KW_RV_F_MSTATUS / 4] = KW_RISCV_MSTATUS_MPP | KW_RISCV_MSTATUS_MPIE;      /* mret: machine mode, interrupts on */
    return f;
}

/* ---- CLINT: 64-bit registers as two words, low word at the lower address --------------------------- */
static uint64_t mtime(void)
{
    uint32_t hi, lo;

    do {
        hi = RV_REG(KW_SOC_CLINT_MTIME_ADDR + 4u);
        lo = RV_REG(KW_SOC_CLINT_MTIME_ADDR);
    } while (hi != RV_REG(KW_SOC_CLINT_MTIME_ADDR + 4u));
    return (uint64_t)hi << 32 | lo;
}

/* Programs the compare register of the caller, which `h` belongs to. Masked. The timer interrupt stays pending until a
 * later time is written, and may be taken once more after that: its handler looks at the clock. */
static void timer_program(const struct kw_rv_hart *h)
{
    uint32_t cmp = KW_SOC_CLINT_MTIMECMP_BASE + 8u * kw_soc_hart_index(h->core);
    uint64_t v = h->ticking ? h->next_tick : ~(uint64_t)0;

    if (h->alarm < v)
        v = h->alarm;
    RV_REG(cmp) = 0xFFFFFFFFu;          /* on the way the register is never below both the old and the new value */
    RV_REG(cmp + 4u) = (uint32_t)(v >> 32);
    RV_REG(cmp) = (uint32_t)v;
}

static void timer_isr(struct kw_rv_hart *h)
{
    uint64_t now = mtime();

#if KW_CFG_TICKLESS
    if (now >= h->alarm) {
        h->alarm = ~(uint64_t)0;
        kw_alarm_isr();                 /* may set the alarm of this hart again */
    }
#endif
    if (h->ticking && now >= h->next_tick) {
        h->next_tick += KW_SOC_MTIME_PER_TICK;          /* a late tick is followed at once by the next one */
        kw_tick_isr();
    }
    timer_program(h);
}

#if KW_CFG_TICKLESS
_Static_assert(KW_SOC_MTIME_PER_TICK == 1u << KW_SOC_MTIME_TICK_SHIFT, "tickless: KW_SOC_MTIME_PER_TICK is a power of two");

uint64_t kw_arch_clock_ticks(void) { return mtime() >> KW_SOC_MTIME_TICK_SHIFT; }

/* The latest alarm is always on the hart that set it last; other harts may hold older, earlier ones: their handlers find
 * nothing due. */
void kw_arch_alarm_set(uint64_t tick)
{
    struct kw_rv_hart *h = kw_rv_hart();

    h->alarm = tick >= ~(uint64_t)0 >> KW_SOC_MTIME_TICK_SHIFT ? ~(uint64_t)0 : tick << KW_SOC_MTIME_TICK_SHIFT;
    timer_program(h);
}
#endif

/* ---- traps ---------------------------------------------------------------------------------------- */
KW_USED void kw_rv_trap_c(uint32_t mcause, uint32_t *frame)
{
    struct kw_rv_hart *h = kw_rv_hart();

    switch (mcause) {
#if KW_CFG_NUM_CORES > 1
    case 0x80000003u:                                           /* machine software interrupt: another core asks */
        RV_REG(KW_SOC_CLINT_MSIP_BASE + 4u * kw_soc_hart_index(h->core)) = 0u;      /* acknowledge first */
        __asm__ volatile("fence o, rw" : : : "memory");         /* ... then look at what was asked */
        kw_ipi_isr();
        return;
#endif
    case 0x80000007u:                                           /* machine timer interrupt */
        timer_isr(h);
        return;
    case 0x8000000Bu:                                           /* machine external interrupt */
        kw_rv_plic_isr(h->core);
        return;
    case 11u:                                                   /* ecall: only a point to switch at */
        frame[KW_RV_F_MEPC / 4] += 4u;                          /* mepc is the address of the ecall itself */
        return;
    default:
        kw_rv_fault(mcause, frame);
    }
}

void kw_arch_start(kw_thread_t *idle)
{
    struct kw_rv_hart *h = kw_rv_hart();

    (void)idle;
    kw_soc_core_init();
    h->alarm = ~(uint64_t)0;
    h->next_tick = mtime() + KW_SOC_MTIME_PER_TICK;
    h->ticking = 1;
    timer_program(h);
    kw_rv_plic_init(h->core);
    kw_riscv_csr_write(mie, KW_RISCV_MIE_MSIE | KW_RISCV_MIE_MTIE | KW_RISCV_MIE_MEIE);
    h->istack_top = kw_arch_hstack[h->core] + KW_CFG_HANDLER_STACK_SIZE;    /* the boot call chain ends here: handlers get */
    kw_rv_enter_idle(istack[h->core] + KW_CFG_IDLE_STACK_SIZE + KW_IDLE_STACK_LOG);             /* the whole stack */
}

void kw_arch_idle(void)
{
#if KW_CFG_TICKLESS
    struct kw_rv_hart *h;
    kw_key_t key = kw_arch_irq_save();  /* wfi ends when an interrupt is pending, masked or not */

    h = kw_rv_hart();
    h->ticking = 0;
    timer_program(h);
#if KW_CFG_LOG_LEVEL > 0
    kw_log_kick();                      /* masked: no handler can store a record between this look and the sleep */
#endif
    __asm__ volatile("wfi");
    h->next_tick = mtime() + KW_SOC_MTIME_PER_TICK;
    h->ticking = 1;
    timer_program(h);
    kw_arch_irq_restore(key);
#else
    __asm__ volatile("wfi");
#endif
}

/* No 64-bit division: KW_CFG_TICK_HZ divides 1000000 (kw_config.h). */
uint64_t kw_arch_time_us(void) { return kw_tick_get() * (1000000u / KW_CFG_TICK_HZ); }

static void fence_i(void *arg)
{
    (void)arg;
    __asm__ volatile("fence rw, rw\n fence.i" : : : "memory");
}

void kw_arch_code_sync(const void *addr, uint32_t len)
{
    (void)addr;
    (void)len;
    __asm__ volatile("fence rw, rw" : : : "memory");
    (void)kw_smp_call(0xFFFFFFFFu, fence_i, NULL);              /* fence.i acts on the calling hart only */
}

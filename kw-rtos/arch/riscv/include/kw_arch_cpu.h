/* kw-rtos: RISC-V (RV32, machine mode) half of kw/kw_arch.h, which includes it and describes every function and constant
 * that the kernel uses. Here: how a RISC-V hart does it, and what the files of arch/riscv share.
 *
 * NEVER ASSEMBLED, NEVER RUN: no compiler for this CPU was at hand. The C code has passed a compiler front end, the
 * assembly text an interpreter (tests/emu/test_riscv.py).
 *
 * Everything runs in machine mode. tp points to the record of the hart (struct kw_rv_hart) from the start code on; gp is
 * never loaded and nothing may be addressed through it. Threads and the handlers of a hart have separate stacks, but the
 * registers of whatever a trap interrupts are saved on the stack of the interrupted code. Handlers do not nest: only a
 * fault can trap inside a handler.
 *
 * There is no counterpart to PendSV. A request to switch threads is a byte in the record of the hart; it is served at the
 * end of the outermost trap, or by an ecall when a thread unmasks.
 *
 * Known limit: the trap entry stores the registers through sp before it looks at anything. If sp points to memory that is
 * not there, the hart traps for ever and writes no fault record: only a watchdog helps.
 *
 * Hooks of kw_soc.h that only a RISC-V needs, all of them macros. Addresses are those of 32-bit registers:
 *   KW_SOC_CLINT_MSIP_BASE     Software interrupts: the word of hart index i at + 4 * i.
 *   KW_SOC_CLINT_MTIMECMP_BASE Timer compare registers: 64 bits, low word first, that of hart index i at + 8 * i.
 *   KW_SOC_CLINT_MTIME_ADDR    The counter that all harts share: 64 bits, low word first.
 *   KW_SOC_MTIME_PER_TICK      Counts of that counter per kernel tick: its frequency divided by KW_CFG_TICK_HZ.
 *   KW_SOC_MTIME_TICK_SHIFT    KW_CFG_TICKLESS: log2 of it; it must be a power of two then.
 *   KW_SOC_PLIC_BASE           Interrupt controller (PLIC). Line n of the devicetree is its source n; 0 does not exist.
 *   KW_SOC_MTVEC_ALIGN         Alignment of the trap table in bytes: a power of two, at least 4, at most 1024.
 *   kw_soc_hart_index(core)    Index of a core in the registers of the CLINT.
 *   kw_soc_plic_context(core)  Number of the machine-mode context of a core in the PLIC.
 *   kw_soc_reset()             Optional: asks the chip for a reset of all harts, for which the architecture has no register.
 *                              Without it kw_arch_reset() stops the calling hart, and only a watchdog resets the chip.
 * A RISC-V needs neither kw_soc_ipi_send() and kw_soc_ipi_ack() nor kw_soc_core_id(). KW_SOC_HAS_GLOBAL_MONITOR says that
 * LR/SC and AMO instructions work between cores (KW_ATOMIC_NATIVE). */
#ifndef KW_ARCH_CPU_H
#define KW_ARCH_CPU_H

#ifndef KW_MODULE_BUILD                 /* a module sees the CPU, not the SoC */
#include <kw_soc.h>
#endif

#if __riscv_xlen != 32 || defined(__riscv_abi_rve)
#error "arch/riscv supports RV32I with the ilp32 ABI"
#endif
#ifndef KW_MODULE_BUILD
#if !KW_CFG_SMP_BARRIER
#error "KW_CFG_SMP_BARRIER=0 is for Cortex-M0, M0+, M3 and M4"
#endif
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE && KW_CFG_NUM_CORES > 1 && !defined(KW_SOC_HAS_GLOBAL_MONITOR)
#error "KW_ATOMIC_NATIVE on several cores needs LR/SC and AMO that work between them (KW_SOC_HAS_GLOBAL_MONITOR in kw_soc.h)"
#endif
#endif

#define KW_ARCH_STACK_ALIGN      16
#define KW_ARCH_STACK_MIN_WORDS  64
#define KW_ARCH_CACHE_LINE       0      /* no data cache in use */
#define KW_ARCH_BUSY_CYCLES_MIN  3      /* lower bound of one turn of kw_arch_busy_wait() */

/* Trap frame on the interrupted stack, 32 words: ra t0-t2 s0 s1 a0-a7 s2-s11 t3-t6 mepc mstatus - - */
#define KW_RV_FRAME       128
#define KW_RV_F_RA        0
#define KW_RV_F_A0        24
#define KW_RV_F_MEPC      112
#define KW_RV_F_MSTATUS   116
/* struct kw_rv_hart: offsets used by assembly */
#define KW_RV_H_ISTACK    0
#define KW_RV_H_SCRATCH   4
#define KW_RV_H_CORE      24
#define KW_RV_H_NEST      25
#define KW_RV_H_PEND      26
#define KW_RV_HART_SIZE   32

#ifndef __ASSEMBLER__
#include <kw/arch/riscv/csr.h>

/* Not static: kernel functions with external linkage may be inline, too, and use these. */
#define KW_RV_INLINE inline __attribute__((always_inline))

/* One per hart. tp points to it for the life of the hart, so neither tp nor gp is part of a thread. */
struct kw_rv_hart {
    void    *istack_top;        /*  0 top of this hart's row of kw_arch_hstack; NULL while its boot code runs there */
    uint32_t scratch;           /*  4 target of the dummy sc.w (KW_ATOMIC_NATIVE) */
    uint64_t alarm;             /*  8 alarm this hart programmed last, mtime counts; all ones: none */
    uint64_t next_tick;         /* 16 next periodic tick, mtime counts */
    uint8_t  core;              /* 24 kernel core number */
    uint8_t  nest;              /* 25 trap nesting depth, 0 in thread and boot code */
    uint8_t  pend;              /* 26 a switch is requested on this hart */
    uint8_t  ticking;           /* 27 the periodic tick is armed */
    uint32_t pad;
};
extern struct kw_rv_hart kw_rv_harts[KW_CFG_NUM_CORES];
/* One stack for handlers per core, block 0 at the lowest address. The boot code of a core runs on its block, too. */
extern uint8_t kw_arch_hstack[KW_CFG_NUM_CORES][KW_CFG_HANDLER_STACK_SIZE];

#define KW_ARCH_KEY_UNMASKED(key) (((key) & KW_RISCV_MSTATUS_MIE) != 0u)

/* Record of the calling hart. Masked: an unmasked thread may move to another hart before it uses the pointer. */
KW_RV_INLINE struct kw_rv_hart *kw_rv_hart(void)
{
    struct kw_rv_hart *h;
    __asm__ volatile("mv %0, tp" : "=r"(h));
    return h;
}
/* A byte of that record in ONE instruction: right for an unmasked thread, too. For bytes that C code does not write. */
#define kw_rv_hart_byte(offset) __extension__ ({ \
    uint32_t kw_v_; \
    __asm__ volatile("lbu %0, %1(tp)" : "=r"(kw_v_) : "i"(offset)); \
    kw_v_; })

KW_RV_INLINE kw_key_t kw_arch_irq_save(void)
{
    uint32_t key;
    __asm__ volatile("csrrci %0, mstatus, 8" : "=r"(key) : : "memory");
    return key & KW_RISCV_MSTATUS_MIE;
}
/* An ecall as a function. Thread, masked, a switch is pended: other threads run before it returns, on any hart. */
void kw_rv_yield(void);
/* A switch that was requested while masked is taken here, by a synchronous trap that saves every register. The thread
 * comes back masked, perhaps on another hart, and unmasks there. */
KW_RV_INLINE void kw_arch_irq_restore(kw_key_t key)
{
    if (key & KW_RISCV_MSTATUS_MIE) {
        if (kw_rv_hart()->pend)
            kw_rv_yield();
        __asm__ volatile("csrsi mstatus, 8" : : : "memory");
    }
}

#if KW_CFG_NUM_CORES == 1
#define kw_arch_core_id() 0u
#else
#define kw_arch_core_id() kw_rv_hart_byte(KW_RV_H_CORE)
/* `msip`: address of the software interrupt word of the target. The fence: it sees what was written before. */
KW_RV_INLINE void kw_rv_ipi_send(uintptr_t msip)
{
    __asm__ volatile("fence w, o" : : : "memory");
    *(volatile uint32_t *)msip = 1u;
}
#define kw_arch_ipi(core) kw_rv_ipi_send(KW_SOC_CLINT_MSIP_BASE + 4u * kw_soc_hart_index(core))
#endif

#define kw_arch_in_isr()      (kw_rv_hart_byte(KW_RV_H_NEST) != 0u)
#define kw_arch_pend_switch() ((void)(kw_rv_hart()->pend = 1))
KW_RV_INLINE void kw_arch_cpu_relax(void) { __asm__ volatile(".4byte 0x0100000F"); }    /* pause: a hint, else a nop */
/* With the I/O bits: it stands between memory and device registers, too (DMA). */
KW_RV_INLINE void kw_arch_mb(void) { __asm__ volatile("fence iorw, iorw" : : : "memory"); }
#ifndef kw_soc_reset
#define kw_soc_reset() ((void)0)
#endif
KW_RV_INLINE void __attribute__((noreturn)) kw_arch_reset(void)
{
    __asm__ volatile("csrci mstatus, 8\n fence iorw, iorw" : : : "memory");
    kw_soc_reset();
    for (;;)                            /* until it takes effect, or until a watchdog helps a chip without the hook */
        __asm__ volatile("nop");
}
#define kw_arch_load(p)     (*(const volatile uint32_t *)(p))
#define kw_arch_store(p, v) ((void)(*(volatile uint32_t *)(p) = (v)))

KW_RV_INLINE uint32_t kw_arch_cycles_local(void) { return kw_riscv_csr_read(mcycle); }
static inline uint64_t kw_arch_cycles_to_us(uint64_t cycles) { return cycles / (KW_CFG_CPU_HZ / 1000000u); }

#if KW_CFG_TICK_FROM_SYSTIMER && !defined(KW_MODULE_BUILD)
#error "KW_CFG_TICK_FROM_SYSTIMER=1 is for a Cortex-M without SysTick: every RISC-V hart has the timer of the architecture"
#endif

#if KW_CFG_TICKLESS
uint64_t kw_arch_clock_ticks(void);
void     kw_arch_alarm_set(uint64_t tick);
#define  kw_arch_clock_skip(n) ((void)(n))
#endif

static inline void kw_arch_dcache_clean(const void *addr, uint32_t len) { (void)addr; (void)len; }
static inline void kw_arch_dcache_invalidate(void *addr, uint32_t len) { (void)addr; (void)len; }
void kw_arch_code_sync(const void *addr, uint32_t len);

/* Hook of kw_soc.h, optional: register writes that an erratum needs on every core. Boot, every core, before its first
 * interrupt. */
#ifndef kw_soc_core_init
#define kw_soc_core_init() ((void)0)
#endif

/* ---- between the files of arch/riscv and arch/common ----------------------------------------------- */
/* Entry of the image on every core. Core 0 goes on to main(), another core waits for its release. Reset, no stack. */
void kw_reset(void);
/* Where a released core enters this image: `core` is its own number, interrupts are masked, it has no stack. Boot. */
void kw_arch_secondary_entry(uint32_t core);
/* Leaves the boot code: goes on as the idle thread on its stack. `stack_top`: one past its last byte, a multiple of 16.
 * Boot, masked, every core, from kw_arch_start(). */
void kw_rv_enter_idle(void *stack_top) __attribute__((noreturn));
/* What the trap entry calls. `frame`: the registers of the interrupted code (KW_RV_F_*). Trap, on the handler stack. */
void kw_rv_trap_c(uint32_t mcause, uint32_t *frame);
/* An exception that is no ecall. Returns only when the faulting thread has been killed. Trap. */
void kw_rv_fault(uint32_t mcause, uint32_t *frame);
/* Lets the interrupt controller interrupt `core`, the caller. Enables no line. Boot, every core. */
void kw_rv_plic_init(uint32_t core);
/* Serves every pending device line of `core`, the caller. Interrupt. */
void kw_rv_plic_isr(uint32_t core);
#endif /* !__ASSEMBLER__ */
#endif /* KW_ARCH_CPU_H */

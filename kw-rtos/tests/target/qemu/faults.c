/* The fault exceptions of ARMv7-M and the record that arch/arm makes of them (kw/kw_fault.h). A thread runs into each kind
 * with known numbers in its registers; the record has to hold exactly these, the thread has to go and the rest to go on.
 * Bits and rules: ARMv7-M Architecture Reference Manual (DDI 0403), B1.5.14 and B3.2.15 to B3.2.18.
 *
 * LAST: what follows, a fault behind which nothing can go on. kw_fault_hook() asks for the removal of the thread all the
 * same and must not get it: kw_fatal_hook(4) has to come.
 *   1 in a thread that has locked the interrupts   2 in an interrupt handler   3 SVC with the interrupts locked
 *   4 the watchdog of the chip raises NMI          5 the FPU is off (KW_CFG_FPU=0): not fatal, the program ends well
 *   6 in a thread that has set the mask that the kernel does not use: PRIMASK with KW_CFG_KERNEL_IRQ_PRIO, else BASEPRI
 *   7 in main(), before the kernel starts */
#include "../kernel/test_image.h"
#include <kw/kw_fault.h>
#include <kw/drv_arch.h>

/* CFSR, HFSR */
#define IACCVIOL    (1u << 0)
#define DACCVIOL    (1u << 1)
#define MMARVALID   (1u << 7)
#define IBUSERR     (1u << 8)
#define PRECISERR   (1u << 9)
#define BFARVALID   (1u << 15)
#define STKERR      (1u << 12)
#define UNDEFINSTR  (1u << 16)
#define INVSTATE    (1u << 17)
#define NOCP        (1u << 19)
#define UNALIGNED   (1u << 24)
#define FORCED      (1u << 30)
#define DEBUGEVT    (1u << 31)
#define CFSR        (*(volatile uint32_t *)0xE000ED28u)
#define HFSR        (*(volatile uint32_t *)0xE000ED2Cu)
#define MPU_CTRL    (*(volatile uint32_t *)0xE000ED94u)
#define MPU_RNR     (*(volatile uint32_t *)0xE000ED98u)
#define MPU_RBAR    (*(volatile uint32_t *)0xE000ED9Cu)
#define MPU_RASR    (*(volatile uint32_t *)0xE000EDA0u)

#define NOTHING     0x70000000u     /* the chip has nothing there */
#define PERIPHERAL  0x40000000u     /* execute never in the memory map of the architecture */

/* The runner reads these. */
KW_USED volatile uint32_t kinds, failed_at, others;

KW_USED volatile uint32_t sp_before;            /* of the thread, at the instruction that faults */
static volatile uint32_t seen;                  /* faults */
static kw_fault_info_t record;
static kw_thread_t victim, tmain, tother;
static uint32_t svictim[128], smain[200], sother[96];
static uint32_t words[4] = { 1, 2, 3, 4 };
KW_USED uint32_t fenced[8] __attribute__((aligned(32)));        /* no access, see fence() */

/* Known registers, then `set`, then one instruction at the label <name>_at, which the record must name. r4 to r11 are not
 * in the record. */
#define VICTIM(name, set, instruction)                                                                      \
    extern const char name##_at[];                                                                          \
    __attribute__((naked, noinline, used)) static void name(void *arg)                                      \
    {                                                                                                       \
        (void)arg;                                                                                          \
        __asm volatile(".syntax unified\n"                                                                  \
                       "    ldr  r1, =sp_before\n    mov  r2, sp\n    str  r2, [r1]\n"                      \
                       "    mov  r1, #0x11111111\n    mov  r2, #0x22222222\n    mov  r3, #0x33333333\n"     \
                       "    mov  r12, #0xCCCCCCCC\n    mov  lr, #0xEEEEEEEE\n    " set "\n"                 \
                       #name "_at:\n    " instruction "\n    b    .\n    .ltorg\n");                        \
    }

VICTIM(v_undefined,  "mov r0, #0", "udf #7")
VICTIM(v_read,       "mov r0, #0x70000000", "ldr r1, [r0]")
VICTIM(v_fetch,      "ldr r0, =0x70000001", "bx r0")
VICTIM(v_never,      "ldr r0, =0x40000001", "bx r0")
/* A call through a null pointer. Bit 0 of the address is clear: ARM state, which the CPU does not have. (For an address
 * that is no multiple of 4 QEMU 11.2 reports UNALIGNED; the manual, B1.5.14, has INVSTATE for every one.) */
VICTIM(v_null,       "mov r0, #0", "bx r0")
VICTIM(v_unaligned,  "ldr r0, =words + 1", "ldm r0, {r1, r2}")
VICTIM(v_fenced,     "ldr r0, =fenced + 12", "ldr r1, [r0]")
VICTIM(v_svc,        "mov r0, #0", "svc #3")
VICTIM(v_debug,      "mov r0, #0", "bkpt #1")                   /* 0xAB is the call of the host */
VICTIM(v_pad,        "mov r0, #0\n    ldr r1, =sp_before\n    sub sp, #4\n    mov r2, sp\n    str r2, [r1]\n"
                     "    mov r1, #0x11111111\n    mov r2, #0x22222222", "udf #8")

/* An FP instruction for a CPU without FPU, or with an FPU that the firmware leaves off: vmov s0, r0; bx lr. As numbers,
 * because the build refuses an image that holds such an instruction. */
static const uint16_t fp_code[] = { 0xEE00, 0x0A10, 0x4770 };
__attribute__((unused)) static void v_nocp(void *arg)
{
    (void)arg;
    ((void (*)(uint32_t))((uintptr_t)fp_code | 1u))(1);
}

/* A region of the MPU over `fenced`; everything else keeps the default map. */
static void fence(uint32_t on)
{
    uint32_t region;

    MPU_CTRL = 0;
    for (region = 0; region < 8u; region++) {   /* reset leaves the regions unknown, or a loader has left its own */
        MPU_RNR = region;
        MPU_RASR = 0;
    }
    if (on) {                                   /* region 7 */
        MPU_RBAR = (uint32_t)(uintptr_t)fenced;
        MPU_RASR = 1u << 28 | 4u << 1 | 1u;     /* execute never, no access, 32 bytes */
        MPU_CTRL = 5u;                          /* ENABLE, PRIVDEFENA */
    }
    __asm volatile("dsb\n isb" : : : "memory");
}

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

int kw_fault_hook(const kw_fault_info_t *f)
{
    record = *f;
    seen++;
    return KW_FAULT_KILL_THREAD;
}

/* Runs one victim and checks the record. pc: of the instruction that the CPU blames. */
static void check(void (*fn)(void *), uint32_t vector, uint32_t cfsr, uint32_t hfsr, uint32_t pc, uint32_t r0)
{
    const kw_fault_info_t *f = &record;
    uint32_t before = seen;

    MUST(kw_thread_create(&victim, "vic", fn, NULL, svictim, sizeof(svictim), 3, KW_AFFINITY_ANY) == KW_OK);
    MUST(kw_thread_join(&victim, 200) == KW_OK && seen == before + 1u && kw_fault_count == seen);
    /* BKPT without a debugger: the manual sets DEBUGEVT (B3.2.16), QEMU 11.2 FORCED. */
    MUST(f->vector == vector && (f->hfsr == hfsr || (hfsr == DEBUGEVT && f->hfsr == FORCED)));
    MUST(f->cfsr == cfsr);
    MUST(f->frame_valid == 1 && f->from_thread == 1 && f->recoverable == 1 && f->stack_overflow == 0 && f->core == 0);
    MUST(f->thread == &victim && f->name[0] == 'v' && f->name[1] == 'i' && f->name[2] == 'c' && f->name[3] == 0);
    MUST(f->pc == (pc & ~1u) && f->r0 == r0);
    if (fn != v_nocp)
        MUST(f->r1 == 0x11111111u && f->r2 == 0x22222222u && f->r3 == 0x33333333u && f->r12 == 0xCCCCCCCCu &&
             f->lr == 0xEEEEEEEEu && f->sp == sp_before);
    MUST((f->xpsr & 0x1FFu) == 0 && ((f->xpsr >> 24) & 1u) == (cfsr == INVSTATE ? 0u : 1u));
    MUST((f->exc_return | 0x10u) == 0xFFFFFFFDu);
    MUST(CFSR == 0 && HFSR == 0);               /* nothing is left for the next fault */
    kinds++;
}

/* A stack pointer that leads nowhere: the next exception cannot put its frame there, and that is all there is to report. */
__attribute__((naked, noinline, used)) static void v_no_stack(void *arg)
{
    (void)arg;
    __asm volatile("mov r0, #0x70000000\n    mov sp, r0\n    b .\n");
}

static void check_no_stack(void)
{
    const kw_fault_info_t *f = &record;
    uint32_t before = seen;

    MUST(kw_thread_create(&victim, "vic", v_no_stack, NULL, svictim, sizeof(svictim), 3, KW_AFFINITY_ANY) == KW_OK);
    MUST(kw_thread_join(&victim, 200) == KW_OK && seen == before + 1u && kw_fault_count == seen);
    MUST(f->vector == KW_FAULT_BUS && f->cfsr == STKERR && f->hfsr == 0);
    MUST(f->frame_valid == 0 && f->from_thread == 1 && f->recoverable == 1 && f->stack_overflow == 1);
    MUST(f->thread == &victim && f->pc == 0 && f->lr == 0 && f->xpsr == 0);     /* nothing read from where no frame is */
    MUST(CFSR == 0 && HFSR == 0);
    kinds++;
}

/* Runs all the time, so that the removal of a thread is a switch to one with contents in its registers. */
static void other(void *arg)
{
    (void)arg;
    for (;;)
        others++;
}

#if LAST == 1 || LAST == 3 || LAST == 6
static void locked(void *arg)
{
    (void)arg;
#if LAST != 6
    (void)kw_irq_lock();
#elif KW_CFG_KERNEL_IRQ_PRIO
    __asm volatile("cpsid i");
#else
    __asm volatile("msr basepri, %0\n isb" : : "r"(0x20u));
#endif
#if LAST != 3
    v_read(NULL);
#else
    v_svc(NULL);
#endif
}
#endif

/* A thread that has run over the end of its stack before it faults. */
static void overrun(void *arg)
{
    (void)arg;
    svictim[0] = 0;
    v_read(NULL);
}

#if LAST == 4
/* CMSDK watchdog (Arm DDI 0479D, 4.5) at 0x40008000: its first time-out is the NMI of the core (AN385, table 5-1). */
static void watchdog(void)
{
    *(volatile uint32_t *)0x40008C00u = 0x1ACCE551u;    /* LOCK: allows writes */
    *(volatile uint32_t *)0x40008000u = 25000u;         /* LOAD: 1 ms */
    *(volatile uint32_t *)0x40008008u = 1u;             /* CONTROL: INTEN */
}
#endif

static uint32_t last_running, seen_before_last;
static void last_begins(void) { seen_before_last = seen; last_running = 1; }
void kw_fatal_hook(int code, kw_thread_t *thread)
{
    const kw_fault_info_t *f = &record;

    (void)thread;
    if (!last_running || code != 4)
        finish(0xF000u + (uint32_t)code);
    MUST(seen == seen_before_last + 1u);        /* the first one: none has been taken for one of a thread that can go */
    MUST(!f->recoverable && f->frame_valid && !f->stack_overflow && kw_fault_count == seen);
#if LAST == 1 || LAST == 6
    MUST(f->from_thread && f->pc == ((uint32_t)(uintptr_t)v_read_at & ~1u) && f->bfar == NOTHING && f->sp == sp_before);
#if (LAST == 1) == (KW_CFG_KERNEL_IRQ_PRIO != 0)        /* BusFault and SVCall have priority 0: BASEPRI does not mask them */
    MUST(f->vector == KW_FAULT_BUS && f->hfsr == 0);
#else                                           /* PRIMASK keeps it back: it becomes a HardFault */
    MUST(f->vector == KW_FAULT_HARD && f->hfsr == FORCED);
#endif
    MUST(f->cfsr == (PRECISERR | BFARVALID));
#elif LAST == 2
    MUST(!f->from_thread && f->vector == KW_FAULT_BUS && f->cfsr == (PRECISERR | BFARVALID) && f->bfar == NOTHING + 4u);
    MUST((f->xpsr & 0x1FFu) == 16u + TEST_LINE);
#elif LAST == 3
#if KW_CFG_KERNEL_IRQ_PRIO
    MUST(f->vector == 11u && f->hfsr == 0);
#else
    MUST(f->vector == KW_FAULT_HARD && f->hfsr == FORCED);
#endif
    MUST(f->from_thread && f->cfsr == 0);
    MUST(f->pc == ((uint32_t)(uintptr_t)v_svc_at & ~1u) || f->pc == ((uint32_t)(uintptr_t)v_svc_at & ~1u) + 2u);
#elif LAST == 4
    MUST(f->vector == 2 && f->hfsr == 0 && f->cfsr == 0);
#elif LAST == 7                                 /* interrupts are masked, and UsageFault is not on yet */
    MUST(f->vector == KW_FAULT_HARD && f->hfsr == FORCED && f->cfsr == UNDEFINSTR && f->from_thread);
    MUST((f->exc_return | 0x10u) == 0xFFFFFFF9u && f->sp == sp_before);         /* thread mode on MSP */
    MUST(f->pc == ((uint32_t)(uintptr_t)v_undefined_at & ~1u) && f->r1 == 0x11111111u && f->lr == 0xEEEEEEEEu);
#endif
    kinds++;
    finish(0);
}

#if LAST == 2
void kw_irq_dispatch(uint32_t line)
{
    if (line == TEST_LINE)
        (void)*(volatile uint32_t *)(NOTHING + 4u);
    finish(0xE001);
}
#endif

static void main_thread(void *arg)
{
    uint32_t thumb = 1u;

    (void)arg;
    check(v_undefined, KW_FAULT_USAGE, UNDEFINSTR, 0, (uint32_t)(uintptr_t)v_undefined_at, 0);
    check(v_read, KW_FAULT_BUS, PRECISERR | BFARVALID, 0, (uint32_t)(uintptr_t)v_read_at, NOTHING);
    MUST(record.bfar == NOTHING);
    check(v_fetch, KW_FAULT_BUS, IBUSERR, 0, NOTHING, NOTHING | thumb);
    check(v_never, KW_FAULT_MEM, IACCVIOL, 0, PERIPHERAL, PERIPHERAL | thumb);
    check(v_null, KW_FAULT_USAGE, INVSTATE, 0, 0, 0);
    check(v_unaligned, KW_FAULT_USAGE, UNALIGNED, 0, (uint32_t)(uintptr_t)v_unaligned_at, (uint32_t)(uintptr_t)words + 1u);
    fence(1);
    check(v_fenced, KW_FAULT_MEM, DACCVIOL | MMARVALID, 0, (uint32_t)(uintptr_t)v_fenced_at, (uint32_t)(uintptr_t)fenced + 12u);
    fence(0);
    MUST(record.mmfar == (uint32_t)(uintptr_t)fenced + 12u);
    check(v_pad, KW_FAULT_USAGE, UNDEFINSTR, 0, (uint32_t)(uintptr_t)v_pad_at, 0);
    MUST(record.xpsr & (1u << 9));                      /* the CPU has put a word below the 4-byte aligned stack */
    /* An SVC is no system call here: a fault of the thread. The return address is that of the next instruction. */
    check(v_svc, 11, 0, 0, (uint32_t)(uintptr_t)v_svc_at + 2u, 0);
    check(v_debug, KW_FAULT_HARD, 0, DEBUGEVT, (uint32_t)(uintptr_t)v_debug_at, 0);
    check_no_stack();
#if !KW_CFG_FPU
    check(v_nocp, KW_FAULT_USAGE, NOCP, 0, (uint32_t)(uintptr_t)fp_code, 1);
#endif
    /* The word at the end of the stack is gone: the switch away from the thread must not stop the system for it. */
    MUST(kw_thread_create(&victim, "vic", overrun, NULL, svictim, sizeof(svictim), 3, KW_AFFINITY_ANY) == KW_OK);
    MUST(kw_thread_join(&victim, 200) == KW_OK && kw_fault_count == seen && record.recoverable);
    others = 0;
    (void)kw_thread_sleep(3);
    MUST(others != 0);
    last_begins();
#if LAST == 1 || LAST == 3 || LAST == 6
    MUST(kw_thread_create(&victim, "vic", locked, NULL, svictim, sizeof(svictim), 3, KW_AFFINITY_ANY) == KW_OK);
#elif LAST == 2
    MUST(kw_arch_irq_enable(TEST_LINE, 3) == KW_OK);
#elif LAST == 4
    watchdog();
#else
    finish(0);
#endif
    (void)kw_thread_sleep(20);
    finish(0xE002);
}

int main(void)
{
    kw_kernel_init();
#if LAST == 7
    last_begins();
    v_undefined(NULL);
#endif
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 4, KW_AFFINITY_ANY);
    (void)kw_thread_create(&tother, "other", other, NULL, sother, sizeof(sother), 9, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

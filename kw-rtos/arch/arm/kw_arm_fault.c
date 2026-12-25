/* kw-rtos, Cortex-M: collects the fault record and removes a killed thread. See kw/kw_fault.h. */
#include "kw_internal.h"
#include <kw/kw_fault.h>
#include "kw_arm_scs.h"

static void parked(void)                /* where a killed thread is sent until PendSV removes it */
{
    for (;;) { }
}

void PendSV_Handler(void);
extern const char kw_arm_switch_saved[];

/* Did the switch handler fault while it saved the registers of the thread behind the frame of the CPU? Then the stack of
 * the thread ends there (stack guard, or no memory below it), and it is the thread that has to go: PendSV is the least
 * urgent exception, so nothing but thread code lies under it. */
static int in_switch_save(uint32_t pc)
{
    return pc >= ((uint32_t)(uintptr_t)PendSV_Handler & ~1u) && pc < (uint32_t)(uintptr_t)kw_arm_switch_saved;
}

#if KW_ARM_V6M
/* ARMv6-M does not say whether stacking failed: is the frame where a frame can be? */
static int frame_in(const uint32_t *frame, const kw_thread_t *t, uint32_t core, int on_psp)
{
    uintptr_t f = (uintptr_t)frame, lo = (uintptr_t)kw_arch_hstack[core], hi = lo + KW_CFG_HANDLER_STACK_SIZE;

    if (on_psp) {                       /* a thread or idle; boot code and handlers use MSP */
        lo = (uintptr_t)(t->stack_base ? t->stack_base : kw_arm_istack[core]);
        hi = lo + (t->stack_base ? t->stack_size : KW_CFG_IDLE_STACK_SIZE + KW_IDLE_STACK_LOG);
#if KW_CFG_MPU_STACK_GUARD
        lo = ((lo + 35u) & ~(uintptr_t)31u) + 32u;      /* nothing was written into the guard block */
#endif
    }
    return !(f & 3u) && f >= lo && f + 32u <= hi;
}
#endif

/* From the fault entries. `frame`: r0-r3, r12, lr, pc, xpsr as stacked. Returns the EXC_RETURN with
 * which the handler is left. No kw_atomic_* before kw_fault_handle() has found the fault recoverable. */
KW_USED uint32_t kw_arm_fault(uint32_t *frame, uint32_t exc_return)
{
    kw_fault_info_t f;
    uint32_t core = kw_arch_core_id(), mask, ipsr, i, below = 32u;
    uint32_t *entry = NULL, entry_return = exc_return;  /* of the switch handler, if it could not save the thread */
    kw_thread_t *t = kw_cpu_current(kw_cpu_ptr(core));

    if (!(exc_return & 8u) && in_switch_save(frame[6])) {
        entry = frame;                  /* the record is that of the thread: where it stood when the switch came */
        exc_return = entry[5];
        __asm volatile("mrs %0, psp" : "=r"(frame));
    }

    for (i = 0; i < sizeof(f); i++)
        ((volatile uint8_t *)&f)[i] = 0;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    __asm volatile("mrs %0, primask" : "=r"(mask));     /* handlers do not change it: state at the fault */
#if !KW_ARM_V6M
    /* Both, whichever the kernel uses: either one keeps the switch back that removes the thread. */
    __asm volatile("mrs %0, basepri" : "=r"(i));
    mask |= i;
#endif
    f.vector = (uint8_t)ipsr;
    f.core = (uint8_t)core;
    f.thread = t;
    f.exc_return = exc_return;
    f.from_thread = (exc_return & 8u) != 0;
#if KW_ARM_V6M
    f.frame_valid = (uint8_t)frame_in(frame, t, core, (exc_return & 4u) != 0);
#else
    f.cfsr = SCB_CFSR;
    f.hfsr = SCB_HFSR;
    f.mmfar = SCB_MMFAR;
    f.bfar = SCB_BFAR;
    f.frame_valid = !(f.cfsr & ((1u << 4) | (1u << 12)));   /* MSTKERR, STKERR: the push itself failed */
#if KW_CFG_FPU
    if (!(exc_return & 0x10u))
        below = 104u;                   /* s0-s15, fpscr and a pad word above the 8 words */
    if (!f.frame_valid)
        SCB_FPCCR &= ~1u;               /* LSPACT: no lazy save into a frame that is not there, whatever the hook does */
#endif
#endif
    f.sp = (uint32_t)(uintptr_t)frame + below;
    if (f.frame_valid) {
        for (i = 0; i < 8; i++)
            (&f.r0)[i] = frame[i];      /* r0 r1 r2 r3 r12 lr pc xpsr */
        f.sp += (frame[7] >> 9) & 1u ? 4u : 0u;     /* the pad word of an 8-byte aligned frame */
    }
    if (entry) {                        /* what the switch needed: below the end of the stack */
        f.sp = (uint32_t)(uintptr_t)frame - 32u;
#if KW_CFG_FPU
        f.sp -= exc_return & 0x10u ? 4u : 68u;
#endif
    }

    if (kw_fault_handle(&f, mask != 0 || ipsr < 3u) == KW_FAULT_KILL_THREAD) {
        /* The dead thread returns into parked() on a fresh frame at the top of its own stack. The
         * pended switch removes it at once, or after a few turns of the loop: the architecture
         * allows, but does not promise, that PendSV is chained before any thread instruction. */
        uint32_t *park = (uint32_t *)(((uintptr_t)t->stack_base + t->stack_size) & ~(uintptr_t)7u) - 8;
        for (i = 0; i < 6; i++)
            park[i] = 0;
        park[6] = (uint32_t)(uintptr_t)parked & ~1u;
        park[7] = 0x01000000u;          /* xpsr: Thumb */
        __asm volatile("msr psp, %0" : : "r"(park) : "memory");
#if !KW_ARM_V6M
        SCB_CFSR = f.cfsr;              /* write one to clear */
        SCB_HFSR = f.hfsr;
#endif
        (void)kw_thread_abort(t);       /* DEAD; pends the switch on this core */
        if (entry) {                    /* the switch handler starts again, with the fresh frame */
            entry[5] = 0xFFFFFFFDu;
            entry[6] = (uint32_t)(uintptr_t)PendSV_Handler & ~1u;
            entry[7] &= ~0x0600FC00u;   /* not in the middle of an IT block or of a store of several registers */
            return entry_return;        /* an open lazy save is that of `entry` itself */
        }
#if KW_CFG_FPU
        SCB_FPCCR &= ~1u;               /* LSPACT: no lazy save into the dead frame */
#endif
        return 0xFFFFFFFDu;             /* thread mode, PSP, frame without FP registers */
    }
    kw_fatal_hook(4, f.thread);
    for (;;) { }
}

/* kw-rtos, Cortex-M: entry of a released core, and the step from boot code to the idle thread. ARMv6-M instructions, used
 * on every Cortex-M. */
#include <kw/kw_arch.h>
    .syntax unified
    .thumb

#if KW_CFG_NUM_CORES > 1
/* r0 = number of the core, interrupts masked, no stack: from the gate of kw/boot_share.h, wherever the core waited. */
    .section .text.kw_arch_secondary_entry, "ax", %progbits
    .global kw_arch_secondary_entry
    .type kw_arch_secondary_entry, %function
    .thumb_func
kw_arch_secondary_entry:
    ldr   r1, =kw_arch_hstack
    adds  r2, r0, #1
    ldr   r3, =KW_CFG_HANDLER_STACK_SIZE
    muls  r2, r3, r2
    adds  r1, r1, r2
    mov   sp, r1                        @ top of this core's handler stack
#if KW_CFG_VECTOR_MODE == KW_VECTOR_VTOR
    ldr   r1, =0xE000ED08               @ VTOR belongs to the core that writes it
    ldr   r2, =kw_vectors
    str   r2, [r1, #0]
    dsb
#endif
#if defined(__ARM_ARCH_7EM__)
    bl    kw_arm_cpu_init
#endif
#if KW_CFG_ATOMIC_SELFTEST
    movs  r0, #2
    bl    kw_arch_atomic_selftest
#endif
    bl    kw_kernel_start               @ does not return
    b     .
    .ltorg
    .size kw_arch_secondary_entry, . - kw_arch_secondary_entry
#endif

/* Interrupts masked, a switch is pended; thread mode on MSP. */
    .section .text.kw_arch_start, "ax", %progbits
    .global kw_arch_start
    .type kw_arch_start, %function
    .thumb_func
kw_arch_start:
    bl    kw_arm_start_prepare          @ r0 = top of this core's idle stack
    msr   psp, r0
    movs  r0, #2
    msr   control, r0                   @ thread mode on PSP, privileged, no FP context
    isb
    bl    kw_arm_hstack_top             @ (on the idle stack now)
    msr   msp, r0                       @ the boot call chain is dead: handlers get the whole stack
#if !KW_ARM_V6M
    movs  r0, #0
    msr   basepri, r0
#endif
    cpsie i
    isb                                 @ the pended PendSV is taken here: the first ready thread runs
    bl    kw_idle_loop
    b     .
    .size kw_arch_start, . - kw_arch_start

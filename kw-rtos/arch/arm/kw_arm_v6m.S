/* kw-rtos, ARMv6-M (Cortex-M0, M0+): context switch and fault entry. */
#include "kw/kw_arch.h"
#if KW_ARM_V6M
    .syntax unified
    .thumb

    .section .text.PendSV_Handler, "ax", %progbits
    .global PendSV_Handler
    .global kw_arm_switch_saved @ up to here kw_arm_fault() takes a fault as one of the thread
    .type PendSV_Handler, %function
    .thumb_func
PendSV_Handler:                 @ thread frame on PSP, low to high:
    mrs   r0, psp               @   r4 r5 r6 r7 r8 r9 r10 r11 | r0 r1 r2 r3 r12 lr pc xpsr
    subs  r0, #32               @ room for r4-r11 below the hardware frame
    stmia r0!, {r4-r7}
    mov   r4, r8
    mov   r5, r9
    mov   r6, r10
    mov   r7, r11
    stmia r0!, {r4-r7}
kw_arm_switch_saved:
    subs  r0, #32               @ r0 = saved sp: the context is complete
    push  {r3, lr}              @ EXC_RETURN stays on MSP (a constant without FPU); 8-byte aligned
    bl    kw_sched_swap         @ r0 = sp of the thread to resume; only MSP is used from here on
    adds  r0, #16
    ldmia r0!, {r4-r7}          @ saved r8-r11; r0 = address of the hardware frame
    mov   r8, r4
    mov   r9, r5
    mov   r10, r6
    mov   r11, r7
    msr   psp, r0
    subs  r0, #32
    ldmia r0!, {r4-r7}          @ saved r4-r7
    pop   {r3, pc}              @ EXC_RETURN into PC in handler mode = exception return
    .size PendSV_Handler, . - PendSV_Handler

    .section .text.HardFault_Handler, "ax", %progbits
    .global HardFault_Handler
    .type HardFault_Handler, %function
    .thumb_func
HardFault_Handler:
    mov   r1, lr                @ EXC_RETURN
    movs  r0, #4
    tst   r0, r1                @ bit 2: 0 = frame on MSP, 1 = frame on PSP
    bne   1f
    mrs   r0, msp
    b     2f
1:  mrs   r0, psp
2:  ldr   r2, =kw_arm_fault
    blx   r2                    @ uint32_t kw_arm_fault(uint32_t *frame, uint32_t exc_return)
    bx    r0                    @ leave with the EXC_RETURN it chose
    .ltorg
    .size HardFault_Handler, . - HardFault_Handler
#endif

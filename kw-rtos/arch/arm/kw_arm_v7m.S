/* kw-rtos, ARMv7-M and ARMv7E-M (Cortex-M3, M4, M7): context switch and fault entry. */
#include "kw/kw_arch.h"
#if !KW_ARM_V6M
    .syntax unified
    .thumb

    .section .text.PendSV_Handler, "ax", %progbits
    .global PendSV_Handler
    .global kw_arm_switch_saved @ up to here kw_arm_fault() takes a fault as one of the thread
    .type PendSV_Handler, %function
    .thumb_func
PendSV_Handler:
#if KW_CFG_FPU
    mrs      r0, psp            @ r4-r11, EXC_RETURN, [s16-s31] | hardware frame of 8 or 26 words
    tst      lr, #0x10          @ bit 4 clear: the thread has an FP context
    it       eq
    vstmdbeq r0!, {s16-s31}     @ also performs the pending lazy save of s0-s15, fpscr
    stmdb    r0!, {r4-r11, lr}  @ EXC_RETURN is part of the thread context
kw_arm_switch_saved:
    bl       kw_sched_swap      @ MSP is 8-byte aligned here, and lr is in the frame
    ldmia    r0!, {r4-r11, lr}
    tst      lr, #0x10
    it       eq
    vldmiaeq r0!, {s16-s31}
    msr      psp, r0
    bx       lr
#else
    mrs   r0, psp               @ r4-r11 | r0 r1 r2 r3 r12 lr pc xpsr
    stmdb r0!, {r4-r11}         @ the context is complete
kw_arm_switch_saved:
    push  {r3, lr}              @ EXC_RETURN; keeps MSP 8-byte aligned
    bl    kw_sched_swap         @ r0 = sp of the thread to resume
    pop   {r3, lr}
    ldmia r0!, {r4-r11}
    msr   psp, r0
    bx    lr
#endif
    .size PendSV_Handler, . - PendSV_Handler

/* One entry for all: kw_arm_fault() reads the number of the exception from IPSR. */
    .section .text.HardFault_Handler, "ax", %progbits
    .global HardFault_Handler
    .global MemManage_Handler
    .global BusFault_Handler
    .global UsageFault_Handler
    .type HardFault_Handler, %function
    .type MemManage_Handler, %function
    .type BusFault_Handler, %function
    .type UsageFault_Handler, %function
    .thumb_func
HardFault_Handler:
    .thumb_func
MemManage_Handler:
    .thumb_func
BusFault_Handler:
    .thumb_func
UsageFault_Handler:
    tst   lr, #4                @ bit 2: 0 = frame on MSP, 1 = frame on PSP
    ite   eq
    mrseq r0, msp
    mrsne r0, psp
    mov   r1, lr
    bl    kw_arm_fault          @ uint32_t kw_arm_fault(uint32_t *frame, uint32_t exc_return)
    bx    r0                    @ leave with the EXC_RETURN it chose
    .size HardFault_Handler, . - HardFault_Handler
#endif

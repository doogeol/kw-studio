/* kw-rtos, ARMv7-M and ARMv7E-M (Cortex-M3, M4, M7): context switch and fault entry.
 * kw-rtos ARMv7-M 및 ARMv7E-M(Cortex-M3, M4, M7)의 문맥 전환과 폴트 진입 코드다. */
#include <kw/kw_arch.h>
#if !KW_ARM_V6M
    .syntax unified
    .thumb

    .section .text.PendSV_Handler, "ax", %progbits
    .global PendSV_Handler
    .global kw_arm_switch_saved @ up to here kw_arm_fault() takes a fault as one of the thread
                                @ 여기까지 발생한 폴트는 kw_arm_fault()가 스레드 폴트로 처리한다.
    .type PendSV_Handler, %function
    .thumb_func
PendSV_Handler:
#if KW_CFG_FPU
    mrs      r0, psp            @ r4-r11, EXC_RETURN, [s16-s31] | hardware frame of 8 or 26 words
                                @ r4-r11, EXC_RETURN, [s16-s31] 뒤에 8 또는 26워드의 하드웨어 프레임이 온다.
    tst      lr, #0x10          @ bit 4 clear: the thread has an FP context
                                @ 비트 4가 0이면 스레드에 FP 문맥이 있다.
    it       eq
    vstmdbeq r0!, {s16-s31}     @ also performs the pending lazy save of s0-s15, fpscr
                                @ 대기 중인 s0-s15와 fpscr의 지연 저장도 수행한다.
    stmdb    r0!, {r4-r11, lr}  @ EXC_RETURN is part of the thread context
                                @ EXC_RETURN은 스레드 문맥에 포함된다.
kw_arm_switch_saved:
    bl       kw_sched_swap      @ MSP is 8-byte aligned here, and lr is in the frame
                                @ 여기서 MSP는 8바이트로 정렬돼 있고 lr은 프레임에 있다.
    ldmia    r0!, {r4-r11, lr}
    tst      lr, #0x10
    it       eq
    vldmiaeq r0!, {s16-s31}
    msr      psp, r0
    bx       lr
#else
    mrs   r0, psp               @ r4-r11 | r0 r1 r2 r3 r12 lr pc xpsr
                                @ 저장 순서는 r4-r11 | r0 r1 r2 r3 r12 lr pc xpsr다.
    stmdb r0!, {r4-r11}         @ the context is complete
                                @ 문맥 저장이 끝났다.
kw_arm_switch_saved:
    push  {r3, lr}              @ EXC_RETURN; keeps MSP 8-byte aligned
                                @ EXC_RETURN을 저장하면서 MSP의 8바이트 정렬을 유지한다.
    bl    kw_sched_swap         @ r0 = sp of the thread to resume
                                @ r0은 재개할 스레드의 sp다.
    pop   {r3, lr}
    ldmia r0!, {r4-r11}
    msr   psp, r0
    bx    lr
#endif
    .size PendSV_Handler, . - PendSV_Handler

/* One entry for all: kw_arm_fault() reads the number of the exception from IPSR.
 * 모든 예외가 한 곳으로 진입한다. kw_arm_fault()가 IPSR에서 예외 번호를 읽는다. */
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
                                @ 비트 2가 0이면 프레임이 MSP에 있고 1이면 PSP에 있다.
    ite   eq
    mrseq r0, msp
    mrsne r0, psp
    mov   r1, lr
    bl    kw_arm_fault          @ uint32_t kw_arm_fault(uint32_t *frame, uint32_t exc_return)
                                @ 호출 원형은 uint32_t kw_arm_fault(uint32_t *frame, uint32_t exc_return)이다.
    bx    r0                    @ leave with the EXC_RETURN it chose
                                @ 이 함수가 고른 EXC_RETURN으로 복귀한다.
    .size HardFault_Handler, . - HardFault_Handler
#endif

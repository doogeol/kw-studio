/* kw-rtos, ARMv6-M (Cortex-M0, M0+): context switch and fault entry.
 * kw-rtos ARMv6-M(Cortex-M0, M0+)의 문맥 전환과 폴트 진입 코드다. */
#include <kw/kw_arch.h>
#if KW_ARM_V6M
    .syntax unified
    .thumb

    .section .text.PendSV_Handler, "ax", %progbits
    .global PendSV_Handler
    .global kw_arm_switch_saved @ up to here kw_arm_fault() takes a fault as one of the thread
                                @ 여기까지 발생한 폴트는 kw_arm_fault()가 스레드 폴트로 처리한다.
    .type PendSV_Handler, %function
    .thumb_func
PendSV_Handler:                 @ thread frame on PSP, low to high:
                                @ PSP의 스레드 프레임을 낮은 주소부터 나열한다.
    mrs   r0, psp               @   r4 r5 r6 r7 r8 r9 r10 r11 | r0 r1 r2 r3 r12 lr pc xpsr
                                @ 저장 순서는 r4 r5 r6 r7 r8 r9 r10 r11 | r0 r1 r2 r3 r12 lr pc xpsr다.
    subs  r0, #32               @ room for r4-r11 below the hardware frame
                                @ 하드웨어 프레임 아래에 r4-r11 공간을 확보한다.
    stmia r0!, {r4-r7}
    mov   r4, r8
    mov   r5, r9
    mov   r6, r10
    mov   r7, r11
    stmia r0!, {r4-r7}
kw_arm_switch_saved:
    subs  r0, #32               @ r0 = saved sp: the context is complete
                                @ r0은 저장한 sp다. 문맥 저장을 마쳤다.
    push  {r3, lr}              @ EXC_RETURN stays on MSP (a constant without FPU); 8-byte aligned
                                @ EXC_RETURN은 MSP에 두고 8바이트로 정렬한다. FPU가 없으면 상수다.
    bl    kw_sched_swap         @ r0 = sp of the thread to resume; only MSP is used from here on
                                @ r0은 재개할 스레드의 sp다. 여기부터는 MSP만 쓴다.
    adds  r0, #16
    ldmia r0!, {r4-r7}          @ saved r8-r11; r0 = address of the hardware frame
                                @ 저장한 r8-r11이다. r0은 하드웨어 프레임 주소다.
    mov   r8, r4
    mov   r9, r5
    mov   r10, r6
    mov   r11, r7
    msr   psp, r0
    subs  r0, #32
    ldmia r0!, {r4-r7}          @ saved r4-r7
                                @ 저장한 r4-r7
    pop   {r3, pc}              @ EXC_RETURN into PC in handler mode = exception return
                                @ 핸들러 모드에서 EXC_RETURN을 PC에 넣으면 예외에서 복귀한다.
    .size PendSV_Handler, . - PendSV_Handler

    .section .text.HardFault_Handler, "ax", %progbits
    .global HardFault_Handler
    .type HardFault_Handler, %function
    .thumb_func
HardFault_Handler:
    mov   r1, lr                @ EXC_RETURN
                                @ EXC_RETURN 값
    movs  r0, #4
    tst   r0, r1                @ bit 2: 0 = frame on MSP, 1 = frame on PSP
                                @ 비트 2가 0이면 프레임이 MSP에 있고 1이면 PSP에 있다.
    bne   1f
    mrs   r0, msp
    b     2f
1:  mrs   r0, psp
2:  ldr   r2, =kw_arm_fault
    blx   r2                    @ uint32_t kw_arm_fault(uint32_t *frame, uint32_t exc_return)
                                @ 호출 원형은 uint32_t kw_arm_fault(uint32_t *frame, uint32_t exc_return)이다.
    bx    r0                    @ leave with the EXC_RETURN it chose
                                @ 이 함수가 고른 EXC_RETURN으로 복귀한다.
    .ltorg
    .size HardFault_Handler, . - HardFault_Handler
#endif

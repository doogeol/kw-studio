/* kw-rtos, Cortex-M: entry of a released core, and the step from boot code to the idle thread. ARMv6-M instructions, used
 * on every Cortex-M.
 * kw-rtos Cortex-M에서 대기 해제된 코어의 진입과 부팅 코드에서 유휴 스레드로 전환하는 과정을 처리한다. 모든 Cortex-M에서 쓰는
 * ARMv6-M 명령이다. */
#include <kw/kw_arch.h>
    .syntax unified
    .thumb

#if KW_CFG_NUM_CORES > 1
/* r0 = number of the core, interrupts masked, no stack: from the gate of kw/boot_share.h, wherever the core waited.
 * r0은 코어 번호다. 인터럽트를 마스킹했고 스택은 없다. 어디서 대기했든 kw/boot_share.h의 게이트를 통해 진입한다. */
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
                                        @ 이 코어의 핸들러 스택 맨 위
#if KW_CFG_VECTOR_MODE == KW_VECTOR_VTOR
    ldr   r1, =0xE000ED08               @ VTOR belongs to the core that writes it
                                        @ VTOR는 쓰는 코어에 속한다.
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
                                        @ 반환하지 않는다.
    b     .
    .ltorg
    .size kw_arch_secondary_entry, . - kw_arch_secondary_entry
#endif

/* Interrupts masked, a switch is pended; thread mode on MSP.
 * 인터럽트가 마스킹돼 있고 전환이 대기 중이다. 스레드 모드에서 MSP를 사용한다. */
    .section .text.kw_arch_start, "ax", %progbits
    .global kw_arch_start
    .type kw_arch_start, %function
    .thumb_func
kw_arch_start:
    bl    kw_arm_start_prepare          @ r0 = top of this core's idle stack
                                        @ r0은 이 코어의 유휴 스택 맨 위다.
    msr   psp, r0
    movs  r0, #2
    msr   control, r0                   @ thread mode on PSP, privileged, no FP context
                                        @ PSP를 쓰는 특권 스레드 모드이며 FP 문맥은 없다.
    isb
    bl    kw_arm_hstack_top             @ (on the idle stack now)
                                        @ 이제 유휴 스택을 쓴다.
    msr   msp, r0                       @ the boot call chain is dead: handlers get the whole stack
                                        @ 부팅 때의 호출 경로는 끝났으므로 핸들러가 스택 전체를 쓴다.
#if !KW_ARM_V6M
    movs  r0, #0
    msr   basepri, r0
#endif
    cpsie i
    isb                                 @ the pended PendSV is taken here: the first ready thread runs
                                        @ 대기 중인 PendSV를 여기서 처리해 첫 준비된 스레드가 실행된다.
    bl    kw_idle_loop
    b     .
    .size kw_arch_start, . - kw_arch_start

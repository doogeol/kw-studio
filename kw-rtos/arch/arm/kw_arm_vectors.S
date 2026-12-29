/* kw-rtos, Cortex-M: vector table of the image and the common entry of the device interrupts. The table is the base of
 * the image (arch/common/image.ld.in).
 *
 * On a CPU without VTOR it is the table in RAM to which the ROM forwards: the ROM reads its address from the relay word
 * of kw/boot_share.h and jumps to the word of the exception with LR and the stacked frame untouched. Its first two words
 * are not handlers; a ROM or loader may take the start address from word 1.
 * kw-rtos Cortex-M의 이미지 벡터 테이블과 장치 인터럽트 공통 진입점이다. 이 테이블이 이미지 시작에
 * 놓인다(arch/common/image.ld.in). VTOR가 없는 CPU에서는 ROM이 예외를 전달하는 RAM 테이블이다. ROM은 kw/boot_share.h의 중계
 * 워드에서 주소를 읽고 LR과 저장된 프레임을 건드리지 않은 채 해당 예외의 워드로 점프한다. 첫 두 워드는 핸들러가 아니다.
 * ROM이나 로더는 워드 1에서 시작 주소를 가져올 수 있다. */
#include <kw/kw_arch.h>
    .syntax unified
    .thumb

    .section .kw_vectors, "a", %progbits
#if KW_ARCH_NUM_IRQS > 112
    .balign 1024
#elif KW_ARCH_NUM_IRQS > 48
    .balign 512
#else
    .balign 256                         /* VTOR: a power of two not below the size; 256 on Cortex-M0+
                                         * VTOR 정렬은 크기 이상인 2의 거듭제곱이다. Cortex-M0+는 256이다. */
#endif
    .global kw_vectors
    .type kw_vectors, %object
kw_vectors:
    .word kw_arch_hstack + KW_CFG_HANDLER_STACK_SIZE    @ stack of core 0 (other cores set their own)
                                                        @ 코어 0의 스택이다. 다른 코어는 각자 설정한다.
    .word kw_reset
    .word HardFault_Handler             @ 2 NMI: reported as a fault, never recoverable
                                        @ 2번 NMI는 폴트로 보고하며 복구할 수 없다.
    .word HardFault_Handler             @ 3
                                        @ 3번 벡터
#if KW_ARM_V6M
    .word 0, 0, 0
#else
    .word MemManage_Handler, BusFault_Handler, UsageFault_Handler
#endif
    .word 0, 0, 0, 0
    .word HardFault_Handler             @ 11 SVCall: no code of the image executes SVC
                                        @ 11번 SVCall이다. 이미지에서 SVC를 실행하는 코드는 없다.
#if KW_ARM_V6M
    .word 0, 0
#else
    .word HardFault_Handler, 0          @ 12 DebugMonitor, 13
                                        @ 12번 DebugMonitor와 13번
#endif
    .word PendSV_Handler
#if KW_ARM_SYSTICK
    .word SysTick_Handler
#else
    .word HardFault_Handler             @ nothing starts it
                                        @ 시작시키는 코드가 없다.
#endif
    .set  line, 0
    .rept KW_ARCH_NUM_IRQS              @ 16 + line
                                        @ 벡터 번호는 16 + line이다.
#if KW_CFG_NUM_CORES > 1
#if KW_IPI_PACKETS
    .if line >= KW_DT_IPI_IRQ
#else
    .if line == KW_DT_IPI_IRQ
#endif
    .word kw_arm_ipi_isr
    .else
    .word kw_arm_irq_entry
    .endif
#else
    .word kw_arm_irq_entry
#endif
    .set  line, line + 1
    .endr
    .size kw_vectors, . - kw_vectors

#if KW_ARCH_NUM_IRQS
    .section .text.kw_arm_irq_entry, "ax", %progbits
    .global kw_arm_irq_entry
    .type kw_arm_irq_entry, %function
    .thumb_func
kw_arm_irq_entry:                       @ every device line; r0-r3 are free, lr = EXC_RETURN
                                        @ 모든 장치 라인이 진입한다. r0-r3은 자유롭게 쓸 수 있고 lr은 EXC_RETURN이다.
    mrs   r0, ipsr
    subs  r0, #16
    ldr   r1, =kw_irq_dispatch          @ void kw_irq_dispatch(uint32_t line)
                                        @ 호출 원형은 void kw_irq_dispatch(uint32_t line)이다.
    bx    r1                            @ its return is the exception return
                                        @ 함수에서 반환하면 바로 예외에서 복귀한다.
    .ltorg
    .size kw_arm_irq_entry, . - kw_arm_irq_entry
#endif

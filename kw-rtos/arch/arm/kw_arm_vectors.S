/* kw-rtos, Cortex-M: vector table of the image and the common entry of the device interrupts. The table is the base of
 * the image (arch/common/image.ld.in).
 *
 * On a CPU without VTOR it is the table in RAM to which the ROM forwards: the ROM reads its address from the relay word
 * of kw/boot_share.h and jumps to the word of the exception with LR and the stacked frame untouched. Its first two words
 * are not handlers; a ROM or loader may take the start address from word 1. */
#include <kw/kw_arch.h>
    .syntax unified
    .thumb

    .section .kw_vectors, "a", %progbits
#if KW_ARCH_NUM_IRQS > 112
    .balign 1024
#elif KW_ARCH_NUM_IRQS > 48
    .balign 512
#else
    .balign 256                         /* VTOR: a power of two not below the size; 256 on Cortex-M0+ */
#endif
    .global kw_vectors
    .type kw_vectors, %object
kw_vectors:
    .word kw_arch_hstack + KW_CFG_HANDLER_STACK_SIZE    @ stack of core 0 (other cores set their own)
    .word kw_reset
    .word HardFault_Handler             @ 2 NMI: reported as a fault, never recoverable
    .word HardFault_Handler             @ 3
#if KW_ARM_V6M
    .word 0, 0, 0
#else
    .word MemManage_Handler, BusFault_Handler, UsageFault_Handler
#endif
    .word 0, 0, 0, 0
    .word HardFault_Handler             @ 11 SVCall: no code of the image executes SVC
#if KW_ARM_V6M
    .word 0, 0
#else
    .word HardFault_Handler, 0          @ 12 DebugMonitor, 13
#endif
    .word PendSV_Handler
#if KW_CFG_ARM_SYSTICK
    .word SysTick_Handler
#else
    .word HardFault_Handler             @ nothing starts it
#endif
    .set  line, 0
    .rept KW_ARCH_NUM_IRQS              @ 16 + line
#if KW_CFG_NUM_CORES > 1
    .if line == KW_DT_IPI_IRQ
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
    mrs   r0, ipsr
    subs  r0, #16
    ldr   r1, =kw_irq_dispatch          @ void kw_irq_dispatch(uint32_t line)
    bx    r1                            @ its return is the exception return
    .ltorg
    .size kw_arm_irq_entry, . - kw_arm_irq_entry
#endif

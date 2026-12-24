@ Start code of the multi-core test programs: every core gets 1 KiB of stack and calls smp_main(core number).
    .syntax unified
    .cpu cortex-m0
    .thumb

    .macro VECTOR name              @ handlers the C file does not define end in 'unexpected'
    .weak \name
    .thumb_set \name, unexpected
    .word \name
    .endm

    .section .vectors, "a"
    .global vectors
vectors:
    .word __stack_top
    .word reset_handler
    VECTOR nmi_handler
    VECTOR hardfault_handler
    .rept 7
    .word unexpected
    .endr
    VECTOR svcall_handler
    .word unexpected
    .word unexpected
    VECTOR pendsv_handler
    VECTOR systick_handler
    .irp n, 0, 1, 2, 3, 4, 5, 6, 7
    VECTOR irq\n\()_handler
    .endr
    .rept 24
    .word unexpected
    .endr

    .text
    .thumb_func
    .global reset_handler
reset_handler:
    ldr r0, =0x40001000             @ COREID
    ldr r0, [r0]
    lsls r1, r0, #10
    mov r2, sp
    subs r2, r2, r1
    mov sp, r2
    bl smp_main
1:  wfi
    b 1b

    .thumb_func
unexpected:                         @ exit code 0xBAD00 + exception number
    mrs r0, ipsr
    ldr r1, =0xBAD00
    adds r0, r0, r1
    ldr r1, =0x40000004
    str r0, [r1]
    b .

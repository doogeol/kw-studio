@ Start code of the driver-core program: that of ../crt/start.S, but the 32 external interrupts go to one entry,
@ as in an image of the architecture layer.
    .syntax unified
    .cpu cortex-m0
    .thumb

    .section .vectors, "a"
    .word __stack_top
    .word reset_handler
    .rept 14
    .word fault_handler             @ no test expects a system exception
    .endr
    .rept 32
    .word irq_entry                 @ external interrupts 0..31
    .endr

    .text
    .thumb_func
    .global reset_handler
reset_handler:
    ldr r0, =__data_load
    ldr r1, =__data_start
    ldr r2, =__data_end
1:  cmp r1, r2
    bhs 2f
    ldmia r0!, {r3}
    stmia r1!, {r3}
    b 1b
2:  ldr r1, =__bss_start
    ldr r2, =__bss_end
    movs r3, #0
3:  cmp r1, r2
    bhs 4f
    stmia r1!, {r3}
    b 3b
4:  bl test_main
    ldr r1, =0x40000004             @ console EXIT register
    str r0, [r1]
    b .

    .thumb_func
fault_handler:
    ldr r1, =0x40000004
    ldr r0, =0xDEAD
    str r0, [r1]
    b .

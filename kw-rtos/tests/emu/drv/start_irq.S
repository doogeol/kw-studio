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

@ Code outside of the image, in the data RAM, as that of a loaded module: it calls through literals and names itself with its
@ start. Both functions end in the call, as GCC writes them on ARMv7-M: the return address is that of the caller, which is
@ firmware.
    .section .data.module, "awx"        @ x: else the assembler takes the two functions for data
    .balign 4
    .global module_start, module_end
module_start:
    .thumb_func
    .global module_get
module_get:                         @ int module_get(const struct kw_device *dev)
    ldr r1, =module_start
    ldr r3, =kw_dev_get_from
    bx r3
    .thumb_func
    .global module_put
module_put:                         @ void module_put(const struct kw_device *dev)
    ldr r1, =module_start
    ldr r3, =kw_dev_put_from
    bx r3
    .ltorg
module_end:

    .text
    .thumb_func
fault_handler:
    ldr r1, =0x40000004
    ldr r0, =0xDEAD
    str r0, [r1]
    b .

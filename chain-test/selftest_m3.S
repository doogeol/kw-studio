@ A small program for one Cortex-M3 that selftest.py runs twice: in cmsim and on QEMU (machine mps2-an385). It sends words through
@ the UART of that machine; both runs have to send the same ones. Nothing here belongs to the chain or to a chip of it.
@
@ rec: sends one register (4 bytes, little endian). flags: sends N Z C V Q, bits 31:27 of the APSR.
    .syntax unified
    .cpu cortex-m3
    .thumb
    .equ UART, 0x40004000
    .equ SCS,  0xE000E000

    .macro rec reg
    push  {r0-r3, r12, lr}
    mov   r0, \reg
    mrs   r1, apsr
    push  {r1, r2}
    bl    send
    pop   {r1, r2}
    msr   apsr_nzcvq, r1
    pop   {r0-r3, r12, lr}
    .endm
    .macro flags
    push  {r0-r3, r12, lr}
    mrs   r0, apsr
    push  {r0, r1}
    bl    send
    pop   {r0, r1}
    msr   apsr_nzcvq, r0
    pop   {r0-r3, r12, lr}
    .endm

    .section .vectors, "a", %progbits
table:
    .word 0x20010000, start, stop, hard, mem, bus, usage, 0, 0, 0, 0, svc, 0, 0, pendsv, systick
    .word irq0, irq1, irq2, irq3
    .balign 256
moved:                                  @ the table after VTOR was set: another handler for the SVC
    .word 0x20010000, start, stop, hard, mem, bus, usage, 0, 0, 0, 0, svc_moved, 0, 0, pendsv, systick
    .word irq0, irq1, irq2, irq3

    .text
    .thumb_func
send:                                   @ r0; changes r0 to r3
    ldr   r1, =UART
    movs  r3, #4
1:  ldr   r2, [r1, #4]
    lsls  r2, r2, #31                   @ transmitter full
    bmi   1b
    str   r0, [r1]
    lsrs  r0, r0, #8
    subs  r3, #1
    bne   1b
    bx    lr

    .global start
    .thumb_func
start:
    ldr   r0, =UART
    movs  r1, #16
    str   r1, [r0, #16]                 @ divider
    movs  r1, #1
    str   r1, [r0, #8]                  @ transmitter on

@ ---- arithmetic and flags
    ldr   r4, =0x80000001
    ldr   r5, =0x7FFFFFFF
    adds  r6, r4, r4
    rec   r6
    flags
    adcs  r6, r5, #0x00FF00FF
    rec   r6
    flags
    sbcs  r6, r5, r4, lsl #3
    rec   r6
    flags
    subs  r6, r4, r5, asr #7
    rec   r6
    flags
    rsbs  r6, r5, r4, ror #13
    rec   r6
    flags
    movs  r6, r4, rrx
    rec   r6
    flags
    orns  r6, r4, r5, lsr #30
    rec   r6
    flags
    bics  r6, r5, #0xAB00AB00
    rec   r6
    flags
    teq   r4, r5, lsl #1
    flags
    umull r6, r7, r4, r5
    rec   r6
    rec   r7
    smlal r6, r7, r4, r5
    rec   r6
    rec   r7
    mls   r6, r4, r5, r7
    rec   r6
    movs  r8, #7
    sdiv  r6, r4, r8
    rec   r6
    udiv  r6, r4, r8
    rec   r6
    ssat  r6, #9, r5, asr #3
    rec   r6
    flags
    usat  r6, #5, r4
    rec   r6
    flags
    ubfx  r6, r5, #5, #11
    rec   r6
    sbfx  r6, r4, #0, #1
    rec   r6
    bfi   r6, r5, #9, #6
    rec   r6
    bfc   r6, #3, #20
    rec   r6
    rbit  r6, r4
    clz   r7, r6
    rec   r6
    rec   r7
    rev16 r6, r5
    revsh r7, r4
    rec   r6
    rec   r7
    uxtb  r6, r5, ror #8
    sxth  r7, r4, ror #16
    rec   r6
    rec   r7
    movw  r6, #0x1234
    movt  r6, #0xFEDC
    rec   r6

@ ---- memory: unaligned words, pairs, write-back, tables
    ldr   r8, =0x20000100
    str   r6, [r8, #3]
    ldr   r7, [r8, #1]
    lsrs  r7, r7, #16
    rec   r7
    strd  r4, r5, [r8, #16]!
    ldrd  r6, r7, [r8], #8
    rec   r6
    rec   r7
    rec   r8
    ldrsh r6, [r8, #-8]
    ldrsb r7, [r8, #-1]
    rec   r6
    rec   r7
    ldrex r6, [r8, #8]
    strex r7, r4, [r8, #8]
    rec   r7
    strex r7, r4, [r8, #8]              @ the monitor is open: not written
    rec   r7
    stmdb r8!, {r4-r7}
    ldmia r8, {r9-r12}
    rec   r8
    rec   r9
    rec   r12
    movs  r6, #2
    tbb   [pc, r6]
2:  .byte (3f-2b)/2, (3f-2b)/2, (4f-2b)/2, (3f-2b)/2
3:  movs  r7, #1
4:  add   r7, r7, #0x100
    rec   r7

@ ---- IT blocks
    cmp   r4, r5
    itete lt
    movlt r6, #1
    movge r6, #2
    addlt r6, r6, #16
    addge r6, r6, #32
    rec   r6
    itt   hi
    subshi r6, r6, #17                  @ sets the flags inside the block
    movhi r6, #99
    rec   r6
    flags

@ ---- exceptions: entry and return, stack, an IT block that is interrupted
    ldr   r10, =SCS
    movs  r11, #0                       @ the handlers note their order here
    ldr   r0, =0x40602000               @ priorities of interrupts 0 to 3: 00 20 60 40
    str   r0, [r10, #0x400]
    ldr   r0, =0x00800000               @ PendSV at 80
    str   r0, [r10, #0xD20]
    movs  r0, #15
    str   r0, [r10, #0x100]
    sub   sp, sp, #4                    @ a stack that is not aligned to 8 bytes
    mov   r9, sp
    svc   #5
    mov   r0, sp
    sub   r0, r0, r9
    rec   r0
    rec   r11
    add   sp, sp, #4
    movs  r0, #0
    cmp   r0, #0
    ittt  eq
    svceq #6                            @ the state of the block goes through the stacked xPSR
    addeq r11, r11, #1
    addeq r11, r11, #1
    rec   r11

@ ---- BASEPRI, priorities, tail-chaining, preemption
    movs  r11, #0
    movs  r0, #0x40
    msr   basepri, r0
    movs  r1, #15
    str   r1, [r10, #0x200]             @ pends all four: only 0 and 1 are above 40
    dsb
    isb
    rec   r11
    movs  r0, #0x20
    msr   basepri_max, r0
    movs  r0, #0x80
    msr   basepri_max, r0               @ would lower the mask: no effect
    mrs   r0, basepri
    rec   r0
    ldr   r0, [r10, #0x200]
    rec   r0
    movs  r0, #0
    msr   basepri, r0
    isb
    rec   r11                           @ 3 (at 40) before 2 (at 60)
    cpsid i
    ldr   r1, =0x10000000
    str   r1, [r10, #0xD04]             @ PendSV
    movs  r1, #4
    str   r1, [r10, #0x200]
    dsb
    isb
    rec   r11
    cpsie i
    isb
    rec   r11                           @ 2, then PendSV, which pends 0 and is interrupted by it
    cpsid f
    movs  r1, #1
    str   r1, [r10, #0x200]
    isb
    mrs   r0, faultmask
    rec   r0
    rec   r11
    cpsie f
    isb
    rec   r11

@ ---- process stack, VTOR, faults
    ldr   r0, =0x20008000
    msr   psp, r0
    movs  r0, #2
    msr   control, r0
    isb
    svc   #7
    mrs   r0, psp
    rec   r0
    rec   r11
    movs  r0, #0
    msr   control, r0
    isb
    ldr   r0, =moved
    str   r0, [r10, #0xD08]
    dsb
    svc   #8
    rec   r11
    ldr   r0, =0x00070000               @ the three faults have handlers of their own
    str   r0, [r10, #0xD24]
    movs  r0, #0x10                     @ division by zero is a fault
    ldr   r1, [r10, #0xD14]
    orr   r1, r1, r0
    str   r1, [r10, #0xD14]
    movs  r0, #0
    sdiv  r0, r4, r0
    udf   #0
    rec   r11
    movs  r0, #0
    str   r0, [r10, #0xD24]             @ without a handler of its own: HardFault
    udf.w #1
    rec   r11

    .thumb_func
stop:                                   @ the end, for QEMU: semihosting SYS_EXIT
    movs  r0, #0x18
    ldr   r1, =0x20026
    bkpt  #0xAB
    b     .

@ r11 = r11 * 16 + number of the event
    .macro note n
    lsl   r11, r11, #4
    add   r11, r11, #\n
    .endm
    .thumb_func
svc:
    tst   lr, #4
    ite   eq
    mrseq r0, msp
    mrsne r0, psp
    rec   lr
    ldr   r1, [r0, #24]
    ldrb  r1, [r1, #-2]                 @ the number in the SVC instruction
    rec   r1
    ldr   r1, [r0, #28]
    rec   r1                            @ stacked xPSR: flags, IT state, alignment
    mrs   r1, ipsr
    rec   r1
    note  9
    bx    lr
    .thumb_func
svc_moved:
    note  12
    bx    lr
    .thumb_func
irq0:
    note  1
    bx    lr
    .thumb_func
irq1:
    note  2
    bx    lr
    .thumb_func
irq2:
    note  3
    bx    lr
    .thumb_func
irq3:
    note  4
    bx    lr
    .thumb_func
pendsv:
    push  {r4, lr}
    note  5
    movs  r1, #1
    str   r1, [r10, #0x200]
    dsb
    isb
    note  6
    pop   {r4, pc}
    .thumb_func
usage:
    note  7
    b     skip
    .thumb_func
hard:
    note  8
    ldr   r1, [r10, #0xD2C]             @ HFSR: forced
    rec   r1
skip:                                   @ goes on behind the instruction, 2 or 4 bytes
    ldr   r1, [r10, #0xD28]
    rec   r1
    str   r1, [r10, #0xD28]
    ldr   r1, [r10, #0xD2C]
    str   r1, [r10, #0xD2C]
    ldr   r1, [sp, #24]
    ldrh  r2, [r1]
    lsrs  r2, r2, #11
    cmp   r2, #0x1D
    ite   lo
    addlo r1, r1, #2
    addhs r1, r1, #4
    str   r1, [sp, #24]
    bx    lr
    .thumb_func
mem:
    .thumb_func
bus:
    .thumb_func
systick:
    movs  r1, #0xEE
    rec   r1
    b     stop
    .ltorg

/* kwemu: program of the simulator's own test (test_kwemu.py). Every check compares a result, or the flags N Z C V, with the
 * value the ARMv6-M Architecture Reference Manual gives; a check that fails executes BKPT with its number. The program
 * ends at the symbol "done". It covers what compiled C code and the start code of the ROM use. */
    .syntax unified
    .cpu cortex-m0
    .thumb

    .macro expect reg, value, n             @ \reg must hold \value; r7 is scratch
    ldr   r7, =\value
    cmp   \reg, r7
    beq   1f
    bkpt  #\n
1:
    .endm

    .macro nzcv value, n                    @ the flags must be \value (N = 8, Z = 4, C = 2, V = 1); r7 is scratch
    mrs   r7, apsr
    lsrs  r7, r7, #28
    cmp   r7, #\value
    beq   1f
    bkpt  #\n
1:
    .endm

    .section .vectors, "a", %progbits
    .word 0x20001000, start, handler, hardfault
    .rept 44
    .word handler
    .endr

    .text
    .global start, done, handler, hardfault, timed, timed_end, spin, sleeper, count_up, poke
    .thumb_func
start:
    @ add, subtract, compare
    ldr   r0, =0x7FFFFFFF
    adds  r1, r0, #1
    nzcv  0x9, 1                            @ signed overflow
    expect r1, 0x80000000, 2
    movs  r2, #0
    subs  r3, r2, #1
    nzcv  0x8, 3                            @ borrow: C = 0
    expect r3, 0xFFFFFFFF, 4
    adds  r3, r3, #1
    nzcv  0x6, 5                            @ zero with carry
    subs  r4, r1, #1
    nzcv  0x3, 6                            @ 0x80000000 - 1: overflow, no borrow
    ldr   r5, =0xFFFFFFFF
    movs  r6, #1
    adds  r5, r5, r6                        @ carry out ...
    adcs  r2, r2                            @ ... carry in: 0 + 0 + 1
    expect r2, 1, 7
    movs  r5, #5
    movs  r6, #7
    subs  r5, r5, r6
    sbcs  r6, r6                            @ all ones after a borrow
    expect r6, 0xFFFFFFFF, 8
    rsbs  r5, r5, #0
    expect r5, 2, 9
    movs  r0, #3
    cmn   r0, r0
    nzcv  0x0, 10
    @ shifts
    ldr   r0, =0x80000001
    lsls  r1, r0, #1
    nzcv  0x2, 11
    expect r1, 2, 12
    lsrs  r1, r0, #1
    nzcv  0x2, 13
    expect r1, 0x40000000, 14
    asrs  r1, r0, #31
    expect r1, 0xFFFFFFFF, 15
    movs  r2, #32
    mov   r1, r0
    lsls  r1, r2                            @ by 32: 0, carry = bit 0
    nzcv  0x6, 16
    mov   r1, r0
    movs  r2, #33
    lsrs  r1, r2                            @ by more than 32: 0, carry = 0
    nzcv  0x4, 17
    mov   r1, r0
    movs  r2, #4
    rors  r1, r2
    expect r1, 0x18000000, 18
    @ logic, multiply, extend, reverse
    ldr   r0, =0x12348680
    ldr   r1, =0x00FF00FF
    mov   r2, r0
    ands  r2, r1
    expect r2, 0x00340080, 19
    mov   r2, r0
    bics  r2, r1
    expect r2, 0x12008600, 20
    mov   r2, r0
    eors  r2, r1
    expect r2, 0x12CB867F, 21
    mvns  r2, r0
    expect r2, 0xEDCB797F, 22
    mov   r2, r0
    muls  r2, r1, r2
    expect r2, 0x1BD1F980, 23
    sxth  r2, r0
    expect r2, 0xFFFF8680, 24
    sxtb  r2, r0
    expect r2, 0xFFFFFF80, 25
    uxtb  r2, r0
    expect r2, 0x80, 26
    rev   r2, r0
    expect r2, 0x80863412, 27
    rev16 r2, r0
    expect r2, 0x34128086, 28
    @ load and store of every size, literal, stack relative, multiple
    ldr   r4, =0x20000100
    ldr   r0, =0x8899AABB
    str   r0, [r4]
    ldrb  r1, [r4, #1]
    expect r1, 0xAA, 29
    ldrh  r1, [r4, #2]
    expect r1, 0x8899, 30
    movs  r2, #0
    ldrsh r1, [r4, r2]
    expect r1, 0xFFFFAABB, 31
    movs  r2, #3
    ldrsb r1, [r4, r2]
    expect r1, 0xFFFFFF88, 32
    movs  r1, #0x11
    strb  r1, [r4, #3]
    strh  r1, [r4]
    ldr   r1, [r4]
    expect r1, 0x11990011, 33
    movs  r1, #1
    movs  r2, #2
    movs  r3, #3
    push  {r1-r3}
    ldr   r0, [sp, #4]
    expect r0, 2, 34
    pop   {r1-r3}
    stmia r4!, {r1-r3}
    expect r4, 0x2000010C, 35
    subs  r4, #12
    ldmia r4, {r0, r2, r4}                  @ the base is in the list: no write back
    expect r4, 3, 36
    @ branches and calls
    bl    leaf
    expect r0, 0x77, 37
    ldr   r3, =leaf
    movs  r0, #0
    blx   r3
    expect r0, 0x77, 38
    movs  r0, #1
    cmp   r0, #2
    bge   bad
    bhs   bad
    blt   1f
bad:
    bkpt  #39
1:  subs  r0, #2                            @ -1: signed less, unsigned higher
    cmp   r0, #2
    bhi   1f
    bkpt  #40
1:  @ banked stack pointer
    ldr   r0, =0x20000800
    msr   psp, r0
    movs  r0, #2
    msr   control, r0
    isb
    push  {r0}
    mrs   r1, psp
    expect r1, 0x200007FC, 41
    pop   {r0}
    movs  r0, #0
    msr   control, r0
    isb
    @ exceptions: r12 counts, IPSR of the last one in r8
    movs  r0, #0
    mov   r12, r0
    svc   #0
    mov   r0, r8
    expect r0, 11, 42
    cpsid i
    ldr   r0, =0xE000E100                   @ enable and pend line 5: it must wait for PRIMASK
    movs  r1, #32
    str   r1, [r0]
    movs  r2, #1
    lsls  r2, r2, #8
    str   r1, [r0, r2]
    mov   r0, r8
    expect r0, 11, 43
    cpsie i
    nop
    mov   r0, r8
    expect r0, 21, 44
    ldr   r0, =0x20000101                   @ unaligned: HardFault, whose handler skips the instruction
    .inst.n 0x6801                          @ ldr r1, [r0]: two bytes long
    mov   r0, r8
    expect r0, 3, 45
    .thumb_func
done:
    b     done

    .thumb_func
leaf:
    push  {r4, lr}
    movs  r0, #0x77
    pop   {r4, pc}

    .thumb_func
handler:                                    @ stores through the frame are not needed: r8 survives an exception
    mrs   r0, ipsr
    mov   r8, r0
    bx    lr
    .thumb_func
hardfault:
    mrs   r0, ipsr
    mov   r8, r0
    ldr   r0, [sp, #24]                     @ stacked PC: go on behind the instruction
    adds  r0, #2
    str   r0, [sp, #24]
    bx    lr

    .thumb_func
timed:                                      @ cycles as in the Cortex-M0 Technical Reference Manual, table 3-1
    push  {r4, lr}                          @ 3
    movs  r0, #3                            @ 1
1:  ldr   r4, [sp]                          @ 2, three times
    muls  r4, r4, r4                        @ 1
    subs  r0, #1                            @ 1
    bne   1b                                @ 3, 3, 1
    dsb                                     @ 4
    pop   {r4, pc}                          @ 6
timed_end:

    .thumb_func
spin:                                       @ waits until the word at r0 is not 0, returns it
    ldr   r1, [r0]
    cmp   r1, #0
    beq   spin
    mov   r0, r1
    bx    lr
    .thumb_func
sleeper:                                    @ sleeps until an interrupt is pending
    cpsid i
    wfi
    b     .
    .thumb_func
count_up:                                   @ r0 = own word: adds 1 for ever
    ldr   r1, [r0]
    adds  r1, #1
    str   r1, [r0]
    b     count_up
    .thumb_func
poke:                                       @ writes r1 to the address r0
    str   r1, [r0]
    b     .
    .ltorg

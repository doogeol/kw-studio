/* kw-rom: the test image that the simulator tests let the ROM load: a small position independent program for a
 * Cortex-M0, used both as "BL1" and as "firmware". It plays the part of the next stage: it takes over exceptions,
 * releases the parked cores, or writes a request into RAM and resets, exactly as the boot contract tells an image to.
 * mkimg.py puts the start address into word 1 of the vector table and chooses what the program does:
 *
 *   word 2  what to do   0 nothing, 1 release the parked cores, 2 take exceptions through the relay word,
 *                        3 write the request `arg` and ask for a system reset
 *   word 3  arg          2: interrupt line to pend; 3: the request word (contract 5.3)
 *
 * Results go to data RAM behind the shared block: D + 0x100 + 4 x n is written here as RESULT n. */
#define RESULT   0x100
#define TABLE    0x200                  /* place of the handler table that mode 2 builds */
#define GATES    48
#define STOP     0x53544F50
#define SEEN     0x5345454E
#define GO       0x474F4F4F
    .syntax unified
    .cpu cortex-m0
    .thumb
    .text
vectors:
    .word 0                             @ initial stack pointer and start address: mkimg.py
    .word 0
    .word 0                             @ what to do
    .word 0                             @ arg
    .word program - vectors             @ for mkimg.py: where the program starts

    .balign 4
program:                                @ r0 = D, the base of data RAM: contract 7
    mov   r6, r0
    ldr   r7, =RESULT
    adds  r7, r7, r6
    adr   r4, vectors_near
    ldr   r5, [r4, #0]
    adds  r4, r4, r5                    @ address of vectors
    ldr   r5, [r4, #12]                 @ arg
    ldr   r4, [r4, #8]
    cmp   r4, #1
    beq   gates
    cmp   r4, #2
    beq   relay
    cmp   r4, #3
    beq   request
sleep:                                  @ interrupts are masked: sleeps for ever, the simulator skips the time
    wfi
    b     sleep
    .balign 4
vectors_near:
    .word vectors - vectors_near

/* Contract 5.4, core 0: for every core below `cores` of the information block. */
gates:
    movs  r5, #GATES
    adds  r5, r5, r6                    @ gate of core 1
    movs  r4, #1
1:  ldrb  r0, [r6, #14]
    cmp   r4, r0
    bhs   sleep
    movs  r0, #0
    str   r0, [r5, #4]
    dmb
    ldr   r0, =STOP
    str   r0, [r5, #0]
    dmb
    ldr   r1, =SEEN
    movs  r2, #200                      @ bounded: a core that never answers stays where it is
2:  ldr   r0, [r5, #4]
    cmp   r0, r1
    beq   3f
    subs  r2, r2, #1
    bne   2b
    b     4f
3:  adr   r0, other_core
    adds  r0, r0, #1
    str   r0, [r5, #8]
    dmb
    ldr   r0, =GO
    str   r0, [r5, #0]
    dmb
4:  adds  r4, r4, #1
    adds  r5, r5, #12
    b     1b

    .balign 4
    .thumb_func
other_core:                             @ r0 = its number; no stack. RESULT 2n = r0, RESULT 2n + 1 = PRIMASK
    ldr   r7, =0x20000000 + RESULT      @ mkimg.py checks that the data RAM of the chip starts there
    lsls  r1, r0, #3
    adds  r1, r1, r7
    str   r0, [r1, #0]
    mrs   r2, primask
    str   r2, [r1, #4]
5:  wfi
    b     5b

/* Contract 5.5: a table in RAM, the relay word, SVC, one interrupt line; then the relay word back to 0 and one more SVC,
 * which the ROM must answer with a system reset. RESULT 2n, 2n + 1 = number and LR of arrival n; RESULT 13 = 1 if the ROM
 * took another entry of the table than that of the exception; RESULT 15 = 1 just before the last SVC. */
relay:
    ldr   r0, =TABLE
    adds  r0, r0, r6
    movs  r2, #0
    str   r2, [r7, #4 * 13]
    adr   r1, wrong_entry
    adds  r1, r1, #1
1:  str   r1, [r0, r2]
    adds  r2, r2, #4
    cmp   r2, #48 * 4
    bne   1b
    adr   r1, handler
    adds  r1, r1, #1
    lsls  r2, r5, #2
    adds  r2, r2, #4 * 16
    str   r1, [r0, r2]                  @ the line; the entry of SVCall follows when the line has arrived
    str   r0, [r6, #0]                  @ the relay word
    dsb
    ldr   r0, =0xE000E100               @ enable the line, make it pending
    movs  r1, #1
    lsls  r1, r1, r5
    str   r1, [r0]
    movs  r2, #1
    lsls  r2, r2, #8
    str   r1, [r0, r2]
    movs  r4, #0                        @ r4 = arrivals
    cpsie i                             @ the line arrives here
    nop
    ldr   r0, [r6, #0]
    lsls  r2, r5, #2
    adds  r2, r2, #4 * 16
    adr   r1, wrong_entry
    adds  r1, r1, #1
    str   r1, [r0, r2]
    adr   r1, handler
    adds  r1, r1, #1
    str   r1, [r0, #4 * 11]             @ SVCall
    movs  r0, #0x5A                     @ r0-r3 must survive: the frame is stacked and nobody touches it
    movs  r1, #0xA5
    svc   #0
    subs  r0, r0, #0x5A
    subs  r1, r1, #0xA5
    orrs  r0, r1
    str   r0, [r7, #4 * 14]             @ RESULT 14 = 0: the interrupted registers came back
    cpsid i
    movs  r0, #0
    str   r0, [r6, #0]
    dsb
    movs  r0, #1
    str   r0, [r7, #4 * 15]
    cpsie i
    svc   #0
    b     sleep

    .balign 4
    .thumb_func
handler:
    lsls  r1, r4, #3
    adds  r1, r1, r7
    mrs   r0, ipsr
    str   r0, [r1, #0]                  @ RESULT 2n = exception number
    mov   r0, lr
    str   r0, [r1, #4]                  @ RESULT 2n + 1 = LR: must still be EXC_RETURN
    adds  r4, r4, #1
    bx    lr

    .balign 4
    .thumb_func
wrong_entry:
    movs  r0, #1
    str   r0, [r7, #4 * 13]
    bx    lr

/* Contract 5.3: the request, then AIRCR.SYSRESETREQ. */
request:
    ldr   r0, =0x3151524B
    str   r0, [r6, #36]
    str   r5, [r6, #40]
    mvns  r5, r5
    str   r5, [r6, #44]
    dsb
    ldr   r0, =0xE000ED0C
    ldr   r1, =0x05FA0004
    str   r1, [r0]
    b     sleep
    .ltorg

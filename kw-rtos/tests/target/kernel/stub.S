/* What a test needs from the code that runs before a firmware, and nothing more: a program at address 0 of the simulated
 * chip that behaves as the boot contract says (kw/boot_share.h has the numbers).
 *
 *   - core 0 clears the relay word, takes the bits 7:0 out of a valid request and drops any other one, writes a valid
 *     information block and enters the image at the base of code RAM with interrupts masked;
 *   - every other core waits at its gate, in registers only, until the firmware releases it;
 *   - every exception goes to the handler that the relay word leads to. Without a table the run ends with exit code 0xB0E.
 *
 * It loads nothing, checks nothing and starts no image twice: the runner has put the firmware into code RAM. Built once,
 * without a board: the addresses are those of scripts/kwemu/devices.py and of the memory map of tests/emu/kernel. */
    .syntax unified
    .cpu cortex-m0
    .thumb

    .equ DATA_RAM,   0x20000000         @ the shared block is its first bytes
    .equ CODE_RAM,   0x10000000
    .equ CONSOLE,    0x40000000         @ +4: exit code
    .equ SMP,        0x40001000         @ +0: number of the reading core, +4: number of cores
    .equ STOP,       0x53544F50
    .equ SEEN,       0x5345454E
    .equ GO,         0x474F4F4F
    .equ REQUEST,    0x3151524B

    .section .text, "ax", %progbits
    .word DATA_RAM + 0x2000             @ no push before the image sets its own stack; any RAM would do
    .word reset
    .rept 14 + 32                       @ every line that an ARMv6-M controller can have
    .word forward
    .endr

    .thumb_func
reset:
    cpsid i
    ldr   r7, =SMP
    ldr   r0, [r7, #0]
    cmp   r0, #0
    bne   park
    ldr   r6, =DATA_RAM
    movs  r0, #0
    str   r0, [r6, #0]                  @ relay word: exceptions stay here
    ldr   r1, [r6, #36]
    ldr   r2, =REQUEST
    cmp   r1, r2
    bne   1f
    ldr   r1, [r6, #40]
    ldr   r2, [r6, #44]
    mvns  r3, r1
    cmp   r2, r3
    bne   1f
    movs  r2, #0xFF
    bics  r1, r2                        @ these bits act in one start only
    str   r1, [r6, #40]
    mvns  r1, r1
    str   r1, [r6, #44]
    b     2f
1:  str   r0, [r6, #36]                 @ no request
2:
    movs  r1, #1
    str   r1, [r6, #4]                  @ version
    ldr   r1, =0x4B7F0001
    str   r1, [r6, #8]                  @ a test chip, ROM version 1
    ldr   r1, [r7, #4]
    lsls  r1, r1, #16
    ldr   r2, =0x00000104               @ medium 4: by stream; reset 1: power-on; flags 0
    orrs  r1, r2
    str   r1, [r6, #12]                 @ byte 2: cores
    ldr   r1, =0x04000000               @ no loader; firmware by stream, how 4
    str   r1, [r6, #16]
    str   r0, [r6, #20]                 @ no slot was rejected
    str   r0, [r6, #24]
    str   r0, [r6, #28]                 @ CPU clock unknown
    mvns  r0, r0                        @ CRC-32 of the 28 bytes from offset 4
    ldr   r5, =0xEDB88320
    adds  r1, r6, #4
    movs  r2, #28
1:  ldrb  r3, [r1]
    adds  r1, r1, #1
    eors  r0, r3
    movs  r4, #8
2:  lsrs  r0, r0, #1
    bcc   3f
    eors  r0, r5
3:  subs  r4, r4, #1
    bne   2b
    subs  r2, r2, #1
    bne   1b
    mvns  r0, r0
    str   r0, [r6, #32]
    ldr   r3, =CODE_RAM                 @ the vector table of the image
    ldr   r2, [r3, #0]
    mov   sp, r2
    ldr   r2, [r3, #4]
    mov   r0, r6                        @ r0, r1: what the contract promises an image
    ldr   r1, =0x4342574B
    bx    r2

park:                                   @ r0 = number of this core
    ldr   r1, =DATA_RAM + 48
    subs  r2, r0, #1
    movs  r3, #12
    muls  r2, r3, r2
    adds  r1, r1, r2
    ldr   r3, =STOP
1:  ldr   r2, [r1, #0]
    cmp   r2, r3
    bne   1b
    ldr   r3, =GO
    ldr   r4, =SEEN
2:  str   r4, [r1, #4]
    ldr   r2, [r1, #0]
    cmp   r2, r3
    bne   2b
    dmb
    ldr   r2, [r1, #8]
    bx    r2                            @ entry(core)

    .thumb_func
forward:                                @ lr and the stacked frame stay untouched
    mrs   r0, ipsr
    lsls  r0, r0, #2
    ldr   r1, =DATA_RAM
    ldr   r1, [r1, #0]
    cmp   r1, #0
    beq   1f
    ldr   r0, [r1, r0]
    bx    r0
1:  ldr   r1, =CONSOLE
    ldr   r0, =0xB0E
    str   r0, [r1, #4]
    b     .
    .ltorg

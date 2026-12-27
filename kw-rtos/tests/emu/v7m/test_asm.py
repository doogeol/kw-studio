"""Assembly that compilers do not write: code in RAM with IT and tables, sleep, timer, many interrupts, sizes in cycles.

The cycle counts come from the instruction table of the Cortex-M3 Technical Reference Manual (Arm DDI 0337), which gives
ranges for some instructions; a count inside the range is right.
"""
from .rig import AIRCR, AREA, CCR, FAULTS, ICSR, IPR, ISER, ISPR, SHCSR, STIR, VTOR, CaseError, Rig, attempt, run_all

PROGRAMS = """
collatz:                            @ IT blocks of four around a loop; r0 = steps from r4 to 1
    movs r0, #0
1:  cmp r4, #1
    beq.w finish
    tst r4, #1
    itete ne
    addne r5, r4, r4, lsl #1
    lsreq r4, r4, #1
    addne r4, r5, #1
    nopeq
    adds r0, #1
    b 1b
tables:                             @ TBH through a register, far and backwards by a second table; r0 = the visits in base 8
    movs r0, #0
    movs r4, #0
    adr r6, 5f
1:  cmp r4, #4
    bhs.w finish
    tbh [r6, r4, lsl #1]
.org_base:
2:  adds r0, #1
    b 4f
3:  adds r0, #2
    b 4f
6:  adds r0, #3
4:  lsls r0, r0, #3
    adds r4, #1
    b 1b
    .balign 4
5:  .hword (6b - .org_base) / 2, (2b - .org_base) / 2, (3b - .org_base) / 2, (2b - .org_base) / 2
strings:                            @ post- and pre-indexed copies backwards and forwards; r0 = a check word
    ldr r1, =0x20008000
    ldr r2, =0x20008100
    movs r3, #0
1:  strb r3, [r1], #1
    adds r3, #7
    cmp r3, #224
    bne 1b
    movs r5, #32
2:  ldrb r3, [r1, #-1]!
    strb r3, [r2], #1
    subs r5, #1
    bne 2b
    ldrd r4, r5, [r2, #-32]!
    ldrh r6, [r2, #7]
    ldrsb r7, [r2]
    eor r0, r4, r5, ror #7
    add r0, r0, r6, lsl #16
    subs r0, r0, r7, asr #1
    b.w finish
wide_sum:                           @ carry chains: (2^96 - 1) + 1 and back, then RRX through three words
    mov r1, #-1
    mov r2, r1
    mov r3, r1
    movs r4, #0
    adds r1, #1
    adcs r2, r2, #0
    adcs r3, r3, #0
    adcs r4, r4, #0
    lsrs r4, r4, #1
    rrxs r3, r3
    rrxs r2, r2
    rrxs r1, r1
    orr r0, r3, r2
    b.w finish
sticky:                             @ Q stays over everything but a write to it
    movs r1, #0
    msr apsr_nzcvq, r1
    movw r1, #0x1234
    ssat r2, #8, r1
    cmp r1, r1
    adds r1, r1, r1
    mrs r0, apsr
    b.w finish
"""


def test_programs(group, out):
    rig = Rig(out, 'programs', PROGRAMS)
    data = bytes((7 * i) & 0xFF for i in range(31, -1, -1))
    word = [int.from_bytes(data[i:i + 4], 'little') for i in range(0, 32, 4)]
    half = int.from_bytes(data[7:9], 'little')
    last = data[0] - 256 * (data[0] > 127)
    check = (word[0] ^ (word[1] >> 7 | word[1] << 25 & 0xFFFFFFFF)) + (half << 16) - (last >> 1) & 0xFFFFFFFF
    steps, value = 0, 27
    while value != 1:
        value, steps = value // 2 if value % 2 == 0 else 3 * value + 1, steps + 1
    visits = 0
    for number in 3, 1, 2, 1:
        visits = (visits + number) * 8
    for label, registers, want in (('collatz', {4: 27}, None), ('tables', {}, visits), ('strings', {}, check),
                                   ('wide_sum', {}, 0x80000000), ('sticky', {}, 0x08000000)):
        def case():
            rig.reset()
            record = rig.go(label, registers, steps=5000)
            group.equal(record.done, steps if want is None else want, label)
        attempt(group, label, case)


PATCH = """
patch:                              @ r4: a function MOVW R0, BX LR in RAM; r5: what is stored into its second halfword
    blx r4
    mov r6, r0
    bic r7, r4, #1
    strh r5, [r7, #2]
    dsb
    isb
    blx r4
    orr r0, r6, r0, lsl #16
    b.w finish
"""


def test_replaced_code(group, out):
    """Only the second half of a 32-bit instruction is replaced, also where it begins a new page of memory."""
    rig = Rig(out, 'patch', PATCH)
    for place in AREA, AREA + 0xFE, AREA + 0x3FE, AREA + 0x7FE, AREA + 0xFFE:
        def case():
            rig.reset()
            rig.m.write_bytes(place, bytes.fromhex('40f23410 7047'))        # movw r0, #0x134; bx lr
                # movw r0, #0x134 다음 bx lr을 실행한다.
            record = rig.go('patch', {4: place | 1, 5: 0x2056})             # movw r0, #0x256
                # movw r0, #0x256 명령
            group.equal(record.done, 0x02560134, f"code replaced at {place + 2:#x}")
        attempt(group, 'replaced code', case)


INTERRUPTS = """
.set mark, 0x40001000
turn_on:
    b.w finish
soft:                               @ STIR from Thread mode; r4 the number
    ldr r5, =0xE000EF00
    str r4, [r5]
    dsb
    isb
    b.w finish
sleep:                              @ WFI with PRIMASK: wakes up, takes the interrupt after CPSIE
    cpsid i
    wfi
    ldr r12, =mark
    movs r0, #1
    str r0, [r12]
    cpsie i
    isb
    movs r0, #3
    str r0, [r12]
    b.w finish
wait_event:
    sev
    wfe
    wfe
    b.w finish
sleep_on_exit:                      @ the thread goes on only after the second interrupt, which ends the mode
    ldr r1, =0xE000ED10
    movs r0, #2
    str r0, [r1]
    ldr r1, =0xE000E200
    movs r0, #1
    str r0, [r1]
    dsb
    isb
    ldr r12, =mark
    movs r0, #7
    str r0, [r12]
    b.w finish
second_ends:
    ldr r12, =0x20008000
    ldr r0, [r12]
    adds r0, #1
    str r0, [r12]
    ldr r12, =mark
    str r0, [r12]
    ldr r12, =0xE000ED10
    cmp r0, #2
    itt eq
    moveq r0, #0
    streq r0, [r12]
    bx lr
event_on_pend:                      @ SEVONPEND: an interrupt that is not enabled ends WFE
    ldr r1, =0xE000ED10
    movs r0, #16
    str r0, [r1]
    sev
    wfe
    wfe
    b.w finish
report:                             @ handler: its number
    mrs r0, ipsr
    ldr r12, =mark
    str r0, [r12]
    bx lr
timer:                              @ r4 the reload value; ends after four SysTicks
    ldr r1, =0xE000E010
    str r4, [r1, #4]
    str r4, [r1, #8]
    movs r2, #7
    str r2, [r1]
1:  cmp r5, #4
    bne 1b
    ldr r0, [r1]
    b.w finish
tick:
    ldr r12, =0x20008000
    ldr r0, [r12]
    adds r0, #1
    str r0, [r12]
    ldr r12, =mark
    str r0, [r12]
    cmp r0, #4
    it eq
    beq 2f
    bx lr
2:  movs r5, #4
    bx lr
"""


def test_interrupts(group, out):
    rig = Rig(out, 'interrupts', INTERRUPTS, interrupts=48)

    def lines():
        """A line of every word of the registers that the controller says it has."""
        rig.reset()
        words = (rig.peek(0xE000E004) & 15) + 1     # ICTR.INTLINESNUM
                                                    # ICTR.INTLINESNUM 필드
        group.equal(words, 2, "ICTR: words of 32 interrupts for 48 lines")
        for irq in 0, 1, 31, 32, 47:
            rig.reset()
            rig.poke(ISER + irq // 32 * 4, 1 << irq % 32)
            rig.hook(16 + irq, 'report')
            record = rig.go('soft', {4: irq})
            group.equal((record.done is not None, record.marks), (True, [16 + irq]), f"interrupt {irq} by STIR")

    def bits():
        """Set and clear registers read the same state; pending of a line that is not enabled."""
        rig.reset()
        rig.poke(ISER, 0x0F)
        rig.poke(ISER + 0x80, 0x05)
        group.equal((rig.peek(ISER), rig.peek(ISER + 0x80)), (0x0A, 0x0A), "ISER, ICER")
        rig.poke(ISPR, 0x50)
        rig.poke(ISPR + 0x80, 0x10)
        group.equal((rig.peek(ISPR), rig.peek(ISPR + 0x80), rig.peek(0xE000E300)), (0x40, 0x40, 0), "ISPR, ICPR, IABR")
        group.equal(rig.peek(ICSR) >> 22 & 1, 1, "ICSR.ISRPENDING")
        rig.poke(IPR + 2, 0xE0, 1)
        group.equal(rig.peek(IPR), 0x00E00000, "IPR by bytes")

    def user_stir():
        for allow in 0, 2:
            rig.reset()
            rig.poke(SHCSR, FAULTS)
            rig.poke(CCR, rig.peek(CCR) & ~2 | allow)
            rig.poke(ISER, 1)
            rig.hook(16, 'report')
            record = rig.go('soft', {4: 0}, control=3)
            if allow:
                group.equal((record.done is not None, record.marks), (True, [16]), "STIR without privilege, USERSETMPEND 1")
            else:
                group.equal((record.ipsr, record.bfar), (5, STIR), "STIR without privilege, USERSETMPEND 0")

    def sleeping():
        rig.reset()
        rig.poke(ISER, 1)
        rig.hook(16, 'report')
        rig.m.at(rig.m.steps + 40, lambda: rig.cpu.set_pending(0))
        record = rig.go('sleep')
        group.equal((record.done is not None, record.marks), (True, [1, 16, 3]), "WFI with PRIMASK")
        rig.reset()
        try:
            rig.go('wait_event')
            group.check(False, "WFE after the event was used up must sleep")
        except CaseError:
            group.equal(rig.cpu.sleeping, 'wfe', "WFE without an event")

    def scr():
        rig.reset()
        rig.m.write32(AREA, 0)
        rig.poke(ISER, 1)
        rig.hook(16, 'second_ends')
        rig.m.at(rig.m.steps + 300, lambda: rig.cpu.set_pending(0))
        record = rig.go('sleep_on_exit')
        group.equal((record.done is not None, record.marks), (True, [1, 2, 7]), "SLEEPONEXIT")
        group.check(rig.times[1] - rig.times[0] > 150, f"SLEEPONEXIT: asleep for {rig.times[1] - rig.times[0]} steps")
        rig.reset()
        rig.m.at(rig.m.steps + 100, lambda: rig.cpu.set_pending(3))
        record = rig.go('event_on_pend')
        group.check(record.done is not None, f"SEVONPEND: {record}")

    def timer():
        rig.reset()
        rig.m.write32(AREA, 0)
        rig.hook(15, 'tick')
        record = rig.go('timer', {4: 199, 5: 0}, steps=3000)
        group.equal((record.done is not None, record.marks), (True, [1, 2, 3, 4]), "SysTick: four periods")
        for before, after in zip(rig.times, rig.times[1:]):
            group.check(abs(after - before - 200) <= 2, f"SysTick: a period of {after - before} steps, not 200")

    def identity():
        rig.reset()
        group.equal(rig.peek(0xE000ED00) & 0xFF0FFFF0, 0x410FC230, "CPUID: a Cortex-M3")
        group.equal(rig.peek(SHCSR), 0, "SHCSR after reset")
        group.equal(rig.peek(AIRCR) & 0x700, 0, "PRIGROUP after reset")
        rig.poke(VTOR, 0x20008100)
        group.equal(rig.peek(VTOR), 0x20008100, "VTOR")
        small = Rig(out, 'small_table', '', interrupts=16)          # a table of 128 bytes
            # 128바이트 테이블
        small.poke(VTOR, 0x20008080)
        group.equal(small.peek(VTOR), 0x20008080, "VTOR in steps of 128 bytes")

    for case in lines, bits, user_stir, sleeping, scr, timer, identity:
        attempt(group, case.__name__, case)


# Instructions, lowest and highest number of cycles.  P, the refill of the pipeline after a branch, is 1 to 3.
# 명령과 최소 및 최대 사이클 수다. 분기 뒤 파이프라인을 다시 채우는 P는 1~3이다.
COUNTS = (('nop', 1, 1), ('add r0, r1, r2, lsl #3', 1, 1), ('movw r0, #1', 1, 1), ('ssat r0, #4, r1', 1, 1), ('bfi r0, r1, #2, #3', 1, 1),
          ('clz r0, r1', 1, 1), ('mul r0, r1, r2', 1, 1), ('mla r0, r1, r2, r3', 2, 2), ('mls r0, r1, r2, r3', 2, 2),
          ('umull r0, r1, r2, r3', 3, 5), ('smull r0, r1, r2, r3', 3, 5), ('umlal r0, r1, r2, r3', 4, 7), ('smlal r0, r1, r2, r3', 4, 7),
          ('udiv r0, r1, r2', 2, 12), ('sdiv r0, r1, r2', 2, 12), ('ldr r0, [r6]', 1, 2), ('str r0, [r6]', 1, 2), ('ldrb r0, [r6, #3]', 1, 2),
          ('ldrd r0, r1, [r6]', 3, 3), ('strd r0, r1, [r6]', 3, 3), ('ldmia r6, {r0-r3}', 5, 5), ('stmia r6, {r0-r3, r7}', 6, 6),
          ('push {r0, r1}\n pop {r0, r1}', 6, 6), ('b 1f\n1:', 2, 4), ('bl 1f\n1:', 2, 4), ('cbz r5, 1f\n nop\n1:', 2, 4), ('cbnz r5, 1f\n nop\n1:', 2, 2),
          ('ldrex r0, [r6]', 2, 2), ('clrex', 1, 1), ('dmb', 1, 4), ('it eq\n nopeq', 1, 2))


def test_cycles(group, out):
    times = 32
    code = ''.join(f"\nt{i}:\n .rept {times}\n {text}\n .endr\ne{i}: b .\n .ltorg\n" for i, (text, _, _) in enumerate(COUNTS))
    rig = Rig(out, 'cycles', code, schedule='cycles')
    for i, (text, low, high) in enumerate(COUNTS):
        def case():
            rig.reset()
            cpu, text_of = rig.cpu, text.replace('\n', ';')
            cpu.regs = [0, 0x12345678, 0x9ABC, 3, 4, 0, 0x20008000, 7, 8, 9, 10, 11, 12, 0x20003000, 0, rig.address(f't{i}')]
            before = cpu.cycles
            rig.m.run(5000, until=rig.address(f'e{i}'))
            taken = cpu.cycles - before
            group.check(low * times <= taken <= high * times + 4, f"{text_of}: {taken / times:.2f} cycles, the manual says {low} to {high}")
        attempt(group, text, case)


def run(out, quick, seed=1):
    return run_all("v7m assembly programs", out, test_programs, test_replaced_code, test_interrupts, test_cycles)

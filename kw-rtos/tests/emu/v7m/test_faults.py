"""The cause of every fault, its address registers, the stacked PC, and to which handler it goes.

Each case runs with the three configurable faults enabled, then disabled (HardFault, FORCED), then from an SVCall handler
that is more urgent than the fault (HardFault again) or less urgent.  B1.5.14 and B3.2.15 of the manual.
"""
from .rig import AREA, BAD, CCR, CFSR, FAULTS, ICSR, IPR, ISER, ISPR, MSP, PSP, RAM_END, SHCSR, SHPR, VTOR, Rig, attempt, run_all

DIV_TRAP, ALIGN_TRAP, IGNORE = 1 << 4, 1 << 3, 1 << 8
MEM, BUS, USAGE = 4, 5, 6
UNDEFINSTR, INVSTATE, INVPC, NOCP, UNALIGNED, DIVBYZERO = (1 << bit for bit in (16, 17, 18, 19, 24, 25))
IACCVIOL, DACCVIOL, IBUSERR, PRECISERR, IMPRECISERR, UNSTKERR, STKERR = 1, 0x82, 0x100, 0x8200, 0x400, 0x800, 0x1000

# name: (code, registers, exception, CFSR, address register or None, stacked PC: None for the instruction at 9: or an address,
#        bits of CCR)
CASES = {
    'udf.n': ("9: udf #1", {}, USAGE, UNDEFINSTR, None, None, 0),
    'udf.w': ("9: udf.w #1", {}, USAGE, UNDEFINSTR, None, None, 0),
    'dsp': ("9: .inst.w 0xfa81f002", {}, USAGE, UNDEFINSTR, None, None, 0),       # SADD8
        # SADD8 명령
    'bx to an even address': ("bx r4", {4: AREA}, USAGE, INVSTATE, None, AREA, 0),
    'blx to an even address': ("blx r4", {4: AREA}, USAGE, INVSTATE, None, AREA, 0),
    'ldr pc, even': ("ldr r1, =0x20008100\n ldr r2, =0x20008000\n str r2, [r1]\n ldr pc, [r1]", {}, USAGE, INVSTATE, None, AREA, 0),
    'pop pc, even': ("push {r4, r5}\n pop {r3, pc}", {5: AREA}, USAGE, INVSTATE, None, AREA, 0),
    'cdp': ("9: cdp p1, #0, c0, c0, c0", {}, USAGE, NOCP, None, None, 0),
    'mrc': ("9: mrc p15, #0, r0, c0, c0", {}, USAGE, NOCP, None, None, 0),
    'vadd.f32': ("9: .inst.w 0xee300a20", {}, USAGE, NOCP, None, None, 0),
    'vpush': ("9: .inst.w 0xed2d8a01", {}, USAGE, NOCP, None, None, 0),
    'ldrd unaligned': ("9: ldrd r0, r1, [r4]", {4: AREA + 2}, USAGE, UNALIGNED, None, None, 0),
    'strd unaligned': ("9: strd r0, r1, [r4]", {4: AREA + 1}, USAGE, UNALIGNED, None, None, 0),
    'ldm unaligned': ("9: ldmia r4!, {r0, r1}", {4: AREA + 2}, USAGE, UNALIGNED, None, None, 0),
    'stm unaligned': ("9: stmdb r4!, {r0, r1}", {4: AREA + 3}, USAGE, UNALIGNED, None, None, 0),
    'ldrex unaligned': ("9: ldrex r0, [r4]", {4: AREA + 2}, USAGE, UNALIGNED, None, None, 0),
    'ldrexh unaligned': ("9: ldrexh r0, [r4]", {4: AREA + 1}, USAGE, UNALIGNED, None, None, 0),
    'ldr unaligned, trap': ("9: ldr r0, [r4]", {4: AREA + 1}, USAGE, UNALIGNED, None, None, ALIGN_TRAP),
    'strh unaligned, trap': ("9: strh r0, [r4]", {4: AREA + 1}, USAGE, UNALIGNED, None, None, ALIGN_TRAP),
    'ldrsh unaligned, trap': ("9: ldrsh r0, [r4, r5]", {4: AREA, 5: 3}, USAGE, UNALIGNED, None, None, ALIGN_TRAP),
    'udiv by zero, trap': ("9: udiv r0, r4, r5", {5: 0}, USAGE, DIVBYZERO, None, None, DIV_TRAP),
    'sdiv by zero, trap': ("9: sdiv r0, r4, r5", {5: 0}, USAGE, DIVBYZERO, None, None, DIV_TRAP),
    'ldr from nowhere': ("9: ldr r0, [r4]", {4: BAD + 8}, BUS, PRECISERR, BAD + 8, None, 0),
    'ldrb from nowhere': ("9: ldrb r0, [r4, #3]", {4: BAD}, BUS, PRECISERR, BAD + 3, None, 0),
    'jump to nowhere': ("bx r4", {4: BAD + 1}, BUS, IBUSERR, None, BAD, 0),
    'jump into device memory': ("bx r4", {4: 0x40001001}, MEM, IACCVIOL, None, 0x40001000, 0),
    'jump into system memory': ("bx r4", {4: 0xE0001001}, MEM, IACCVIOL, None, 0xE0001000, 0),
    'jump to an EXC_RETURN from a thread': ("bx r4", {4: 0xFFFFFFF9}, MEM, IACCVIOL, None, 0xFFFFFFF8, 0),
}
# Stores that fail: precise, or imprecise through the write buffer, whose stacked PC then is somewhere later.
# 저장 실패는 정확한 결함이거나 쓰기 버퍼를 거친 부정확한 결함이다. 후자의 경우 스택에 쌓인 PC는 더 뒤의 위치를 가리킨다.
STORES = {'str to nowhere': ("9: str r0, [r4]\n dsb", {4: BAD}, BAD), 'strb to nowhere': ("9: strb r0, [r4]\n dsb", {4: BAD + 1}, BAD + 1),
          'stm to nowhere': ("9: stmia r4!, {r0, r1}\n dsb", {4: BAD + 16}, BAD + 16)}
QUIET = {'ldr unaligned': ("ldr r0, [r4]", {4: AREA + 1}, 0), 'ldrb with the trap': ("ldrb r0, [r4]", {4: AREA + 1}, ALIGN_TRAP),
         'udiv by zero': ("udiv r0, r4, r5", {5: 0}, 0), 'udiv with the trap': ("udiv r0, r4, r5", {5: 3}, DIV_TRAP),
         'skipped udf': ("cmp r4, r4\n it ne\n udfne.n #0", {}, 0), 'skipped nocp': ("cmp r4, r4\n it ne\n cdpne p1, #0, c0, c0, c0", {}, 0),
         'skipped load': ("cmp r4, r4\n it ne\n ldrne r0, [r4]", {4: BAD}, 0),
         'svc': ("svc #0", {}, 0)}
# Accesses that would update their base register r4, and the base with which they fail.
# 기준 레지스터 r4를 갱신할 접근과 실패할 때의 기준 주소다.
WRITE_BACK = [(text, BAD + 0x40) for text in (
    'ldr r0, [r4], #4', 'ldr r0, [r4, #4]!', 'ldr r0, [r4, #-4]!', 'ldrb r0, [r4], #1', 'ldrh r0, [r4, #2]!', 'ldrsb r0, [r4], #1', 'ldrsh r0, [r4, #2]!',
    'str r0, [r4], #4', 'str r0, [r4, #4]!', 'str r0, [r4], #-4', 'strb r0, [r4], #1', 'strb r0, [r4, #1]!', 'strh r0, [r4], #2', 'strh r0, [r4, #-2]!',
    'ldrd r0, r1, [r4], #8', 'ldrd r0, r1, [r4, #8]!', 'strd r0, r1, [r4], #8', 'strd r0, r1, [r4, #-8]!',
    'ldmia.n r4!, {r0, r1}', 'ldmia.w r4!, {r0, r1, r8}', 'ldmdb r4!, {r0, r1}', 'stmia.n r4!, {r0, r1}', 'stmia.w r4!, {r0, r1, r8}', 'stmdb r4!, {r0, r1}')]
WRITE_BACK += [('ldmia r4!, {r0, r1, r2, r3}', RAM_END - 8), ('stmia r4!, {r0, r1, r2, r3}', RAM_END - 8)]     # the third word fails
    # 세 번째 워드에서 실패한다.


def code_of(cases):
    lines = ['.text']
    for number, case in enumerate(cases.values()):
        lines += [f'.balign 4\nc{number}:', case[0], 'b.w finish', f'.set at{number}, {"9b" if "9:" in case[0] else f"c{number}"}', '.ltorg']
    return '\n'.join(lines) + """
in_svc:                             @ the case inside a handler: r4, r5 as in the thread, r6 the code
    bx r6
enter:
    svc #0
back:
    bx lr
"""


def check_cause(group, rig, what, record, exception, cfsr, address, pc, forced):
    want = 3 if forced else exception
    ok = record.done is None and record.ipsr == want and record.cfsr == cfsr and record.hfsr == (0x40000000 if forced else 0)
    if not group.check(ok, f"{what}: {record}, expected exception {want}, CFSR {cfsr:#x}, HFSR {0x40000000 if forced else 0:#x}"):
        return
    if address is not None:
        group.equal(record.bfar, address, f"{what}: BFAR")
    frame = rig.frame(record)
    group.equal(frame[6], pc, f"{what}: stacked PC")
    group.equal(frame[7] >> 24 & 1, 0 if cfsr == INVSTATE else 1, f"{what}: T bit of the stacked xPSR")


def test_causes(group, out):
    rig = Rig(out, 'causes', code_of(CASES))
    ways = [('enabled', FAULTS, None, None, False), ('disabled', 0, None, None, True), ('from an urgent handler', FAULTS, 0x40, 0x40, True),
            ('from a less urgent handler', FAULTS, 0xC0, 0x40, False), ('with PRIMASK', FAULTS, 'primask', None, True)]
    for number, (name, (_, registers, exception, cfsr, address, pc, ccr)) in enumerate(CASES.items()):
        for way, shcsr, svc, fault, forced in ways:
            what = f"{name}, {way}"
            in_handler = isinstance(svc, int)
            if in_handler and 'EXC_RETURN' in name:
                continue                            # in a handler this is a return
                                                    # 핸들러 안에서는 반환으로 처리된다.

            def case():
                rig.reset()
                rig.poke(SHCSR, shcsr)
                rig.poke(CCR, rig.peek(CCR) | ccr)
                if fault is not None:
                    for handler in (MEM, BUS, USAGE):
                        rig.poke(SHPR + handler, fault, 1)
                    rig.poke(SHPR + 11, svc, 1)
                    rig.hook(11, 'in_svc')
                if svc == 'primask':
                    rig.cpu.primask = 1
                start = rig.address(f'c{number}')
                record = rig.go('enter' if in_handler else start, {**registers, 6: start | 1})
                rig.cpu.primask = 0
                check_cause(group, rig, what, record, exception, cfsr, address, rig.address(f'at{number}') if pc is None else pc, forced)
                if not in_handler:
                    group.equal(record.lr, 0xFFFFFFFD, f"{what}: EXC_RETURN")
            attempt(group, what, case)


def test_stores(group, out):
    rig = Rig(out, 'stores', code_of(STORES))
    for number, (name, (_, registers, address)) in enumerate(STORES.items()):
        for shcsr in FAULTS, 0:
            def case():
                rig.reset()
                rig.poke(SHCSR, shcsr)
                record = rig.go(f'c{number}', registers)
                group.check(record.done is None and record.ipsr == (5 if shcsr else 3) and record.cfsr in (PRECISERR, IMPRECISERR),
                            f"{name}: {record}")
                if record.done is None and record.cfsr == PRECISERR:
                    group.equal((record.bfar, rig.frame(record)[6]), (address, rig.address(f'at{number}')), f"{name}: BFAR, PC")
            attempt(group, name, case)


def test_quiet(group, out):
    """What must not fault: the same instructions without their trap bit, and faults behind a condition that is false."""
    rig = Rig(out, 'quiet', code_of(QUIET))
    for number, (name, (_, registers, ccr)) in enumerate(QUIET.items()):
        def case():
            rig.reset()
            rig.poke(SHCSR, FAULTS)
            rig.poke(CCR, rig.peek(CCR) | ccr)
            rig.hook(11, 'back')
            record = rig.go(f'c{number}', registers)
            group.check(record.done is not None, f"{name}: {record}")
        attempt(group, name, case)


SPECIAL = """
jump:
    bx r4
masked_svc:
    cpsid i
at_svc:
    svc #5
    nop
    b.w finish
plain_svc:
    svc #5
after_svc:
    b.w finish
breakpoint:
    bkpt #1
    b.w finish
ignored:                            @ r4 a bad address: ignored at priority -1 with CCR.BFHFNMIGN
    cpsid f
    ldr r0, [r4]
    cpsie f
    b.w finish
locked:
    cpsid f
    udf #0
    b.w finish
pend:                               @ r4 a bit of the first interrupts
    ldr r5, =0xE000E200
    str r4, [r5]
    dsb
    isb
    b.w finish
break_psp:                          @ handler: the thread gets a stack that is not there
    msr psp, r4
    bx lr
bad_base:                           @ r4: two words before the end of RAM
    ldmia r4!, {r0, r1, r2, r3}
    b.w finish
bad_post:
    ldr r0, [r4], #4
    b.w finish
bad_pair:
    ldrd r0, r1, [r4, #8]!
    b.w finish
call_svc:
    svc #0
    b.w finish
keep:                               @ handler: base register for the record, then the recorder
    ldr r12, =0x40001000
    str r4, [r12]
    b.w record
skip_udf:                           @ handler of UsageFault: steps over the 16-bit instruction, leaves CFSR alone
    mrs r0, psp
    ldr r1, [r0, #24]
    adds r1, #2
    str r1, [r0, #24]
    ldr r12, =0x40001000
    ldr r2, =0xE000ED28
    ldr r1, [r2]
    str r1, [r12]
    str r1, [r2]                    @ clears what it has read
    ldr r1, [r2]
    str r1, [r12]
    bx lr
skip_keep:                          @ handler: steps over the 16-bit instruction; CFSR, MMFAR and BFAR for the record, all left alone
    mrs r0, psp
    ldr r1, [r0, #24]
    adds r1, #2
    str r1, [r0, #24]
    ldr r12, =0x40001000
    ldr r2, =0xE000ED28
    ldr r1, [r2]
    str r1, [r12]
    ldr r1, [r2, #12]
    str r1, [r12]
    ldr r1, [r2, #16]
    str r1, [r12]
    bx lr
two_loads:
    ldr r0, [r4]
    ldr r0, [r5]
    b.w finish
pend_at:                            @ r4 a bit, r5 the register that it is written to
    str r4, [r5]
    dsb
    isb
    b.w finish
active_words:                       @ handler of an interrupt: the eight words of NVIC_IABR, then the recorder
    ldr r12, =0x40001000
    ldr r2, =0xE000E300
    movs r1, #8
1:  ldr r0, [r2], #4
    str r0, [r12]
    subs r1, #1
    bne 1b
    b.w record
two_faults:
    udf #0
    b.w finish
nested_udf:                         @ handler of UsageFault with a mistake of its own
    udf #1
in_it:                              @ the third of four instructions behind IT is undefined
    movs r0, #0
    cmp r0, #0
    itett eq
    moveq r0, #1
    movne r0, #2
    udfeq.n #0
    moveq r0, #3
    b.w finish
unprivileged:                       @ r4 a system register
    ldr r0, [r4]
    b.w finish
"""


def test_write_back(group, out):
    """An access that fails leaves its base register alone.  A chip may report a store late: then it has gone on."""
    keep = "\nkeep:\n ldr r12, =0x40001000\n str r4, [r12]\n b.w record\n"
    code = '\n'.join(f".balign 4\nw{number}:\n {text}\n dsb\n b.w finish" for number, (text, _) in enumerate(WRITE_BACK))
    rig = Rig(out, 'write_back', ".text\n" + code + keep)
    for number, (text, base) in enumerate(WRITE_BACK):
        for shcsr, exception in (FAULTS, BUS), (0, 3):
            def case():
                rig.reset()
                rig.poke(SHCSR, shcsr)
                rig.hook(exception, 'keep')
                record = rig.go(f'w{number}', {4: base})
                late = text[0] == 's' and record.cfsr == IMPRECISERR
                group.check(record.ipsr == exception and (late or record.marks == [base]),
                            f"{text} with r4 = {base:#x}: {record}, r4 {[hex(x) for x in record.marks]} in the handler")
            attempt(group, text, case)


def test_two_addresses(group, out):
    """Two faults without a look at CFSR in between.  The Cortex-M3 has one fault address register: the second address
    replaces the first one, and its VALID bit the other one (TRM, notes on MMFAR and BFAR)."""
    rig = Rig(out, 'two_addresses', SPECIAL, mpu=True)
    memory, bus = (AREA, 0x82, 1), (BAD, 0x8200, 2)                     # address, CFSR, index of its register in the marks
        # 주소, CFSR, 표시 목록에서 해당 레지스터의 인덱스
    for first, second in (memory, bus), (bus, memory), (memory, memory), (bus, bus):
        def case():
            rig.reset()
            rig.poke(SHCSR, FAULTS)
            for register, value in (0xE000ED98, 0), (0xE000ED9C, AREA), (0xE000EDA0, 1 << 28 | 4 << 1 | 1), (0xE000ED94, 5):
                rig.poke(register, value)
            for exception in MEM, BUS:
                rig.hook(exception, 'skip_keep')
            record = rig.go('two_loads', {4: first[0], 5: second[0]})
            what = f"loads from {first[0]:#x} and {second[0]:#x}"
            if not group.check(record.done is not None and len(record.marks) == 6, f"{what}: {record}, {len(record.marks)} marks"):
                return
            one, two = record.marks[:3], record.marks[3:]
            group.equal((one[0], one[first[2]]), (first[1], first[0]), f"{what}: CFSR and address after the first")
            group.equal((two[0], two[second[2]]), (first[1] & ~0x8080 | second[1], second[0]), f"{what}: CFSR and address after the second")
        attempt(group, 'two addresses', case)


def test_lines(group, out):
    """One interrupt of each word of the NVIC registers, the first and the last one of the chip."""
    rig = Rig(out, 'lines', SPECIAL, interrupts=240)
    icer, icpr = 0xE000E180, 0xE000E280

    def words(register):
        return [rig.peek(register + 4 * i) for i in range(8)]
    for line in 0, 31, 32, 63, 64, 95, 96, 127, 128, 159, 160, 191, 192, 223, 224, 239:
        def case():
            at, bit = 4 * (line // 32), 1 << line % 32
            only, none = [bit if i == line // 32 else 0 for i in range(8)], [0] * 8
            rig.reset()
            for name, on, off in ('enabled', ISER, icer), ('pending', ISPR, icpr):
                rig.poke(on + at, bit)
                group.equal((words(on), words(off)), (only, only), f"interrupt {line} {name}")
                rig.poke(off + at, bit)
                group.equal((words(on), words(off)), (none, none), f"interrupt {line} not {name} any more")
            rig.poke(ISER + at, bit)
            rig.hook(16 + line, 'active_words')
            record = rig.go('pend_at', {4: bit, 5: ISPR + at})
            group.equal((record.ipsr, record.marks), (16 + line, only), f"interrupt {line} through ISPR: exception, IABR")
        attempt(group, f'interrupt {line}', case)


def test_special(group, out):
    rig = Rig(out, 'special', SPECIAL)

    def fresh(shcsr=FAULTS):
        rig.reset()
        rig.poke(SHCSR, shcsr)

    def svc():
        fresh()
        record = rig.go('plain_svc')
        group.equal((record.ipsr, record.cfsr, record.hfsr), (11, 0, 0), "svc: exception, CFSR, HFSR")
        group.equal(rig.frame(record)[6], rig.address('after_svc'), "svc: the stacked PC is the next instruction")
        fresh()
        record = rig.go('masked_svc')
        rig.cpu.primask = 0
        group.equal((record.ipsr, record.cfsr, record.hfsr), (3, 0, 0x40000000), "svc with PRIMASK: exception, CFSR, HFSR")
        group.equal(rig.frame(record)[6], rig.address('at_svc') + 2, "svc with PRIMASK: the stacked PC is still the next instruction")

    def breakpoint():
        fresh()
        record = rig.go('breakpoint')
        group.equal((record.ipsr, record.hfsr >> 31), (3, 1), "bkpt without a debugger: HardFault, HFSR.DEBUGEVT")
        group.equal(record.dfsr >> 1 & 1, 1, "bkpt: DFSR.BKPT")
        group.equal(rig.frame(record)[6], rig.address('breakpoint'), "bkpt: stacked PC")

    def ignored():
        fresh()
        rig.poke(CCR, rig.peek(CCR) | IGNORE)
        record = rig.go('ignored', {4: BAD})
        group.check(record.done is not None, f"load from nowhere with FAULTMASK and BFHFNMIGN: {record}")

    def lockup(label, registers=()):
        def case():
            fresh()
            group.raises(lambda: rig.go(label, registers), 'ockup', f"lockup ({label})")
        return case

    def stacking():
        # The BusFault comes first only if it is more urgent; else it waits until the handler of the interrupt is done.
        # BusFault의 우선순위가 더 높을 때만 먼저 처리한다. 그 외에는 인터럽트 핸들러가 끝날 때까지 기다린다.
        for bus, interrupt, first in (0x40, 0x80, 5), (0x80, 0x40, 16), (0x40, 0x40, 16):
            fresh()
            rig.poke(ISER, 1)
            rig.poke(SHPR + 5, bus, 1)
            rig.poke(IPR, interrupt, 1)
            record = rig.go('pend', {4: 1}, psp=BAD + 0x100)
            group.equal((record.ipsr, record.cfsr, record.hfsr), (first, STKERR, 0),
                        f"no stack, BusFault {bus:#x}, interrupt {interrupt:#x}: exception, CFSR, HFSR")
            group.equal(record.shcsr >> 14 & 1, first == 16, "no stack: BUSFAULTPENDED")
            fresh(0)
            rig.poke(ISER, 1)
            record = rig.go('pend', {4: 1}, psp=BAD + 0x100)
            group.equal((record.ipsr, record.cfsr, record.hfsr), (3, STKERR, 0x40000000), "no stack, BusFault disabled")

    def unstacking():
        for shcsr, exception, hfsr in (FAULTS, 5, 0), (0, 3, 0x40000000):
            fresh(shcsr)
            rig.hook(11, 'break_psp')
            record = rig.go('call_svc', {4: BAD + 0x40})
            group.equal((record.ipsr, record.cfsr, record.hfsr), (exception, UNSTKERR, hfsr), "return to no stack: exception, CFSR, HFSR")
            group.equal(record.lr, 0xFFFFFFFD, "return to no stack: LR is the failed EXC_RETURN")

    def vector():
        fresh()                                     # a table whose entry for interrupt 16 is behind the end of its memory
                                                    # 인터럽트 16의 항목이 메모리 끝을 벗어나는 테이블
        table = 0x20040000
        rig.m.map_ram(table, 0x80)
        rig.m.write_bytes(table, rig.m.read_bytes(0, 0x80))
        rig.poke(ISER, 1 << 16)
        rig.poke(VTOR, table)
        record = rig.go('pend', {4: 1 << 16})
        group.equal((record.ipsr, record.hfsr), (3, 2), "vector read error: exception, HFSR.VECTTBL")
        rig.reset()

    def last_halfword():
        fresh()                                     # a 32-bit instruction of which only the first half exists
                                                    # 앞 절반만 존재하는 32비트 명령
        rig.m.write_bytes(RAM_END - 2, b'\x40\xf2')
        record = rig.go('jump', {4: RAM_END - 1})
        group.equal((record.ipsr, record.cfsr, rig.frame(record)[6]), (5, IBUSERR, RAM_END - 2), "half an instruction at the end of memory")

    def base_restored():
        for label, base in ('bad_base', RAM_END - 8), ('bad_post', BAD), ('bad_pair', BAD):
            fresh()
            rig.hook(5, 'keep')
            record = rig.go(label, {4: base})
            group.equal((record.ipsr, record.marks), (5, [base]), f"{label}: a load that faults leaves its base register alone")

    def sticky():
        fresh()
        rig.hook(6, 'skip_udf')
        rig.poke(CFSR, 0xFFFFFFFF)
        record = rig.go('two_faults')
        group.equal((record.done is not None, record.marks), (True, [UNDEFINSTR, 0]), "CFSR: ones written clear the bits")

    def nested():
        fresh()
        rig.hook(6, 'nested_udf')
        record = rig.go('two_faults')
        group.equal((record.ipsr, record.cfsr, record.hfsr), (3, UNDEFINSTR, 0x40000000), "a fault inside its own handler")
        group.equal((record.lr, record.shcsr & 8), (0xFFFFFFF1, 8), "a fault inside its own handler: LR, USGFAULTACT")

    def unprivileged():
        for address in SHCSR, ICSR, 0xE000E010, ISER, VTOR:
            fresh()
            record = rig.go('unprivileged', {4: address}, control=3)
            group.equal((record.ipsr, record.cfsr, record.bfar), (5, PRECISERR, address), f"unprivileged read of {address:#x}")

    def in_it():
        fresh()
        record = rig.go('in_it')
        frame = rig.frame(record)
        # ITETT EQ is 0000 1001 with the first two instructions done: 0000 0100 in bits 26:25 (low) and 15:10 (high)
        # ITETT EQ의 0000 1001은 처음 두 명령 실행 후 0000 0100이 된다. 비트 26:25에 하위 부분, 15:10에 상위 부분을 둔다.
        group.equal((record.ipsr, frame[0], frame[7] & 0x0600FC00), (6, 1, 0x01 << 10), "UDF in an IT block: exception, r0, IT bits")
        fresh()
        rig.hook(6, 'skip_udf')
        record = rig.go('in_it')
        group.check(record.done is not None, f"UDF in an IT block, stepped over: {record}")

    def active():
        for label, exception, bit, registers in ('two_faults', 6, 3, {}), ('bad_post', 5, 1, {4: BAD}):
            fresh()
            record = rig.go(label, registers)
            group.equal(record.shcsr, FAULTS | 1 << bit, f"SHCSR in the handler of exception {exception}")
        group.equal((record.psp, record.msp), (PSP - 32, MSP), "the frame is on the process stack")

    for case in (svc, breakpoint, ignored, lockup('locked'), stacking, unstacking, vector, last_halfword, base_restored, sticky, nested, in_it, unprivileged, active):
        attempt(group, case.__name__, case)


def run(out, quick, seed=1):
    return run_all("v7m faults", out, test_causes, test_stores, test_quiet, test_write_back, test_two_addresses,
                   test_lines, test_special)

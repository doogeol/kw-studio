"""Exception model tests in machine code: entry and return, priorities, masking, sleep, faults, lockup.

Each scenario is a small assembly program with its own vector table.  The programs report through the
console (one character per event, so the order of events is the console text), through registers that
exceptions do not touch (r4-r11) and through memory; the expected values follow from the ARMv6-M ARM,
chapter B1.5, and are explained next to each check.
"""
import re

import harness
from kwemu import EmuError

STACK_TOP = 0x20002000
PRELUDE = r"""
    .syntax unified
    .cpu cortex-m0
    .thumb
    .equ STACK_TOP, 0x20002000
    .equ CONSOLE, 0x40000000
    .equ SYST_CSR, 0xE000E010
    .equ NVIC_ISER, 0xE000E100
    .equ NVIC_ICER, 0xE000E180
    .equ NVIC_ICPR, 0xE000E280
    .equ NVIC_ISPR, 0xE000E200
    .equ NVIC_IPR0, 0xE000E400
    .equ ICSR, 0xE000ED04
    .equ AIRCR, 0xE000ED0C
    .equ SCR, 0xE000ED10
    .equ SHPR2, 0xE000ED1C
    .equ SHPR3, 0xE000ED20
    .equ PENDSVSET, 1 << 28

    .macro PUT char                 @ print one character; keeps every register (not the flags)
    push {r0, r1}
    movs r0, #\char
    ldr r1, =CONSOLE
    str r0, [r1]
    pop {r0, r1}
    .endm

    .macro EXIT reg=r0              @ end the run with the exit code in a register
    ldr r1, =CONSOLE + 4
    str \reg, [r1]
    b .
    .ltorg
    .endm

    .macro SYSTICK period           @ r0 = SYST_CSR; interrupt every \period clocks
    ldr r0, =SYST_CSR
    movs r1, #\period - 1
    str r1, [r0, #4]
    movs r1, #0
    str r1, [r0, #8]
    movs r1, #7
    str r1, [r0]
    .endm
"""
VECTORS = {2: 'nmi', 3: 'hardfault', 11: 'svcall', 14: 'pendsv', 15: 'systick', **{16 + i: f"irq{i}" for i in range(32)}}


def program(body):
    """A complete source: the vector table points to the handlers the body defines, else to 'unexpected'."""
    table = ['    .section .vectors, "a"', "    .word STACK_TOP", "    .word reset + 1"]
    for number in range(2, 48):
        name = VECTORS.get(number)
        defined = name and re.search(rf"^({name}:|\s*\.equ {name},)", body, re.M)
        table.append(f"    .word {name if defined else 'unexpected'} + 1")
    return PRELUDE + "\n".join(table) + """
    .text
unexpected:                         @ exit code 0xBAD00 + exception number
    mrs r0, ipsr
    ldr r1, =0xBAD00
    adds r0, r0, r1
    EXIT
""" + body + "\n    .text\n    .ltorg\n"


def start(out, name, body, **options):
    return harness.machine_for(harness.assemble(out, "exc_" + name, program(body)), **options)


def finish(group, name, machine, console, text=None, steps=20000):
    """Run to the EXIT macro and compare the console text."""
    try:
        reason = machine.run(steps)
    except EmuError as error:
        return group.check(False, f"{name}: {error.report}")
    ok = group.check(reason == 'exit' and machine.exit_code >> 8 != 0xBAD,
                     f"{name}: runs to its end ({reason}, exit code {machine.exit_code}, pc {machine.cores[0].pc:#x})")
    if text is not None:
        ok &= group.equal(console.text, text, f"{name}: order of events")
    return ok


def test_svc(group, out):
    """SVC: arguments and result travel through the stacked frame."""
    machine, elf, console = start(out, "svc", """
reset:
    movs r0, #5
    movs r1, #7
    movs r2, #0
    cmp r2, #0                      @ flags nZCv, to be found in the stacked xPSR
    svc #0x2A
after_svc:
    mov r4, r0                      @ the handler's result
    mrs r3, apsr
    mov r8, r3
    EXIT
svcall:
    mov r5, lr                      @ EXC_RETURN
    mrs r6, ipsr
    mov r7, sp                      @ the frame: the thread ran on the main stack
    ldr r1, [r7, #0]                @ stacked r0 and r1 are the arguments
    ldr r2, [r7, #4]
    adds r1, r1, r2
    ldr r2, [r7, #24]               @ stacked PC: the instruction after the SVC
    subs r2, #2
    ldrb r2, [r2]                   @ so the SVC number is the byte before it
    adds r1, r1, r2
    str r1, [r7, #0]                @ result: replaces the stacked r0
    movs r1, #0
    cmp r1, #1                      @ spoil the flags: the thread must get its own back
    ldr r2, =views                  @ the flags are Nzcv now, IPSR is 11
    mrs r1, apsr
    str r1, [r2, #0]
    mrs r1, ipsr
    str r1, [r2, #4]
    mrs r1, epsr
    str r1, [r2, #8]
    mrs r1, iapsr
    str r1, [r2, #12]
    mrs r1, eapsr
    str r1, [r2, #16]
    mrs r1, iepsr
    str r1, [r2, #20]
    mrs r1, xpsr
    str r1, [r2, #24]
    bx lr
    .bss
views: .space 28
""")
    cpu = machine.cores[0]
    finish(group, "svc", machine, console)
    frame = STACK_TOP - 0x20
    group.equal([machine.read32(elf.symbol("views") + 4 * i) for i in range(7)],
                [0x80000000, 11, 0, 0x8000000B, 0x80000000, 11, 0x8000000B],
                "svc: MRS of APSR, IPSR, EPSR, IAPSR, EAPSR, IEPSR and XPSR in the handler")
    group.equal(cpu.control, 0, "svc: CONTROL after the return to the main stack")
    group.equal(cpu.regs[4], 5 + 7 + 0x2A, "svc: result written to the stacked r0 comes back in r0")
    group.equal(cpu.regs[5], 0xFFFFFFF9, "svc: EXC_RETURN for thread mode on the main stack")
    group.equal(cpu.regs[6], 11, "svc: IPSR in the handler is the SVCall exception number")
    group.equal(cpu.regs[7], frame, "svc: 8 words are pushed below the 8-byte aligned stack pointer")
    group.equal(cpu.regs[8], 0x60000000, "svc: the thread's flags (Z, C) are restored by the return")
    group.equal(machine.read32(frame + 0x18), elf.symbol("after_svc"), "svc: stacked PC is the instruction after SVC")
    group.equal(machine.read32(frame + 0x1C), 0x61000000, "svc: stacked xPSR has the flags, the T bit, IPSR 0")
    group.equal([machine.read32(frame + 4 * i) for i in range(1, 6)], [7, 0, 0, 0, 0xFFFFFFFF],
                "svc: stacked r1, r2, r3, r12 and LR")
    group.equal((cpu.sp, cpu.xpsr & 0x3F), (STACK_TOP, 0), "svc: back in thread mode with the stack pointer restored")


def test_transparency(group, out):
    """An interrupt leaves r0-r12, LR, both stack pointers and the flags of the interrupted code alone."""
    machine, elf, console = start(out, "transparency", """
reset:
    ldr r0, =NVIC_ISER
    movs r1, #1
    str r1, [r0]
point:
    nop
    b point
irq0:                               @ overwrites everything a handler may overwrite, and the flags
    mrs r1, apsr
    mvns r1, r1
    msr apsr_nzcvq, r1
    ldr r0, =0xBADBAD00
    mov r1, r0
    mov r2, r0
    mov r3, r0
    mov r12, r0
    mov r0, lr
    mov lr, r1
    bx r0
""")
    cpu = machine.cores[0]
    machine.run(20, until=elf.symbol("point"))
    for control, stack in ((0, "main"), (2, "process")):
        changed = []
        for flags in range(16):
            cpu.control = control
            cpu.msp, cpu.psp = STACK_TOP - 4 * (flags & 1), 0x20001000 - 4 * (flags >> 1 & 1)
            for i in range(13):
                cpu.regs[i] = 0x01010101 * (16 * flags + i)
            cpu.lr, cpu.xpsr = 0x12340000 + flags, flags << 28 | 1 << 24
            before = cpu.regs[:], cpu.xpsr, cpu.msp, cpu.psp, cpu.control
            cpu.set_pending(0)
            reason = machine.run(50, until=elf.symbol("point"))
            after = cpu.regs[:], cpu.xpsr, cpu.msp, cpu.psp, cpu.control
            if reason != 'until' or after != before or cpu.active or cpu.pending:
                changed.append((flags, before, after))
        group.equal(changed, [], f"transparency: 16 interrupts on the {stack} stack, with all flag combinations")

    machine, elf, console = start(out, "lost_t", """
reset:
    svc #0
after_svc:
    b .
svcall:
    movs r0, #0
    str r0, [sp, #28]               @ an xPSR without the T bit
    bx lr
hardfault:
    ldr r4, [sp, #24]
    ldr r5, [sp, #28]
    EXIT r5
""")
    finish(group, "frame without the T bit", machine, console)
    group.equal((machine.cores[0].regs[4], machine.exit_code), (elf.symbol("after_svc"), 0),
                "transparency: the T bit comes from the frame, so the thread faults at its next instruction")


def test_svc_nesting(group, out):
    """SVC inside handlers: it preempts a handler of lower priority and escalates to HardFault inside its own."""
    machine, elf, console = start(out, "svc_nesting", """
reset:
    ldr r0, =NVIC_IPR0
    movs r1, #0xC0
    str r1, [r0]                    @ IRQ0 has the lowest priority, SVCall the highest
    ldr r0, =NVIC_ISER
    movs r1, #1
    str r1, [r0]
    movs r7, #0
    ldr r0, =NVIC_ISPR
    str r1, [r0]
    PUT 'T'
    movs r7, #1
    svc #1
    PUT 'U'
    EXIT
irq0:
    push {lr}
    PUT '('
    svc #0
    PUT ')'
    pop {pc}
svcall:
    PUT 's'
    cmp r7, #0
    beq 1f
    svc #2                          @ SVCall cannot preempt itself
after_nested:
    PUT 'n'
1:  bx lr
hardfault:
    PUT 'H'
    ldr r6, [sp, #24]
    bx lr
""")
    finish(group, "svc nesting", machine, console, "(s)TsHnU")
    group.equal(machine.cores[0].regs[6], elf.symbol("after_nested"), "svc nesting: an escalated SVC keeps the return "
                "address of an SVCall, the next instruction (B1.5.4, B1.5.6)")


def test_pop_return(group, out):
    """Compiled handlers return with POP {..., pc}: to the thread on the process stack, and to a handler."""
    machine, elf, console = start(out, "pop_return", """
reset:
    ldr r0, =NVIC_IPR0
    movs r1, #0x80
    str r1, [r0]                    @ IRQ1 (0x00) preempts IRQ0 (0x80)
    ldr r0, =NVIC_ISER
    movs r1, #3
    str r1, [r0]
    ldr r0, =0x20001000
    msr psp, r0
    movs r0, #2
    msr control, r0
    isb
    movs r4, #44
    ldr r0, =NVIC_ISPR
    movs r1, #1
    str r1, [r0]
    PUT 'T'
    EXIT r4
irq0:
    push {r4, lr}
    movs r4, #1
    PUT '0'
    ldr r0, =NVIC_ISPR
    movs r1, #2
    str r1, [r0]
    PUT 'a'
    cmp r4, #1
    bne unexpected                  @ IRQ1 must have restored r4
    pop {r4, pc}                    @ 0xFFFFFFFD from the main stack
irq1:
    push {r4, r5, lr}
    movs r4, #2
    PUT '1'
    pop {r4, r5, pc}                @ 0xFFFFFFF1
""")
    cpu = machine.cores[0]
    finish(group, "pop return", machine, console, "01aT")
    group.equal((machine.exit_code, cpu.control, cpu.psp, cpu.msp), (44, 2, 0x20001000, STACK_TOP),
                "pop return: the thread has its registers and both stack pointers back")


def test_systick_model(group, out):
    """SYST_CVR and COUNTFLAG at many points in time, against a model that counts clock by clock."""
    lines, rng = [], 12345
    for i in range(150):                # reads of CVR and CSR with 0..15, sometimes 40, other instructions in between
                                        # CVR과 CSR을 읽는 사이에 다른 명령을 0~15개, 때로는 40개 실행한다.
        rng = rng * 1103515245 + 12345 & 0x7FFFFFFF
        lines += ["    nop"] * (rng >> 16 & 15 if i % 9 else 40)
        lines.append("    ldr r1, [r0, #8]" if rng >> 8 & 1 else "    ldr r1, [r0]")
        if i % 37 == 36:
            lines.append("    str r1, [r0, #8]")
    for reload in (0, 1, 6, 23):        # with 0 the counter never starts
                                        # 0이면 카운터가 시작되지 않는다.
        for csr in (5, 7):              # without and with TICKINT; PRIMASK keeps the handler away
                                        # TICKINT를 끈 경우와 켠 경우다. PRIMASK가 핸들러 진입을 막는다.
            machine, elf, console = start(out, f"systick_{reload}_{csr}", f"""
reset:
    cpsid i
    ldr r0, =SYST_CSR
    b 1f
    .ltorg
1:  movs r1, #{reload}
    str r1, [r0, #4]
    str r1, [r0, #8]
    movs r1, #{csr}
    str r1, [r0]
enabled:
""" + "\n".join(lines) + "\n    EXIT\n")
            cpu = machine.cores[0]
            machine.run(100, until=elf.symbol("enabled"))
            count, flag, seen, expected = 0, 0, [], []
            while machine.exit_code is None:
                code = machine.read16(cpu.pc)
                machine.step()
                flag |= count == 1                              # one clock: count down, or reload
                                                                # 한 클록에 값을 줄이거나 다시 로드한다.
                count = count - 1 if count else reload
                if code == 0x6881:                              # LDR r1, [r0, #8]: SYST_CVR
                                                                # LDR r1, [r0, #8]로 SYST_CVR을 읽는다.
                    seen.append(cpu.regs[1])
                    expected.append(count)
                elif code == 0x6801:                            # LDR r1, [r0]: SYST_CSR, which clears COUNTFLAG
                                                                # LDR r1, [r0]으로 SYST_CSR을 읽으면 COUNTFLAG가 지워진다.
                    seen.append(cpu.regs[1])
                    expected.append(flag << 16 | csr)
                    flag = 0
                elif code == 0x6081:                            # STR r1, [r0, #8] clears the counter and COUNTFLAG
                                                                # STR r1, [r0, #8]로 카운터와 COUNTFLAG를 지운다.
                    count = flag = 0
            group.check(len(seen) == 150 and seen == expected,
                        f"systick model: reload {reload}, CSR {csr}: {len(seen)} reads, first differences "
                        f"{[(i, s, e) for i, (s, e) in enumerate(zip(seen, expected)) if s != e][:3]}")
            group.equal(cpu.pending, 1 << 15 if csr & 2 and reload else 0, "systick model: SysTick is pending only with TICKINT")


def test_pendsv(group, out):
    """PendSV from thread mode runs at once; from a handler of the same priority after that handler."""
    machine, elf, console = start(out, "pendsv", """
reset:
    PUT 'A'
    ldr r0, =ICSR
    ldr r1, =PENDSVSET
    str r1, [r0]                    @ taken right after this instruction
    PUT 'B'
    svc #0
    PUT 'C'
    cpsid i                         @ PENDSTSET / PENDSTCLR / PENDSVCLR while nothing can be taken
    ldr r1, =1 << 26 | 1 << 28
    str r1, [r0]
    ldr r5, [r0]
    ldr r1, =1 << 25 | 1 << 27
    str r1, [r0]
    ldr r6, [r0]
    cpsie i
    PUT 'D'
    EXIT
pendsv:
    PUT 'P'
    bx lr
svcall:
    PUT 'S'
    ldr r0, =ICSR
    ldr r1, =PENDSVSET
    str r1, [r0]                    @ PendSV has the same priority as SVCall: it stays pending
    ldr r4, [r0]
    PUT 's'
    bx lr
""")
    cpu = machine.cores[0]
    finish(group, "pendsv", machine, console, "APBSsPCD")
    group.equal(cpu.regs[4], 0x1000E00B, "pendsv: ICSR in the SVCall handler: PENDSVSET, VECTPENDING 14, VECTACTIVE 11")
    group.equal(cpu.regs[5], 0x1400E000, "pendsv: ICSR with PendSV and SysTick pending: PendSV goes first")
    group.equal(cpu.regs[6], 0, "pendsv: PENDSVCLR and PENDSTCLR remove the pending state")


def test_systick(group, out):
    """SysTick: exact period, current value, COUNTFLAG, polling without interrupt."""
    machine, elf, console = start(out, "systick", """
reset:
    ldr r0, =SYST_CSR
    movs r1, #99
    str r1, [r0, #4]                @ reload 99: one period is 100 clocks
    movs r1, #0
    str r1, [r0, #8]
    movs r1, #7
enable:
    str r1, [r0]
    ldr r2, [r0, #8]                @ one clock later the counter has been reloaded
    ldr r3, [r0, #8]                @ and one more
    mov r10, r2
    mov r11, r3
    ldr r4, =ticks
wait:
    ldr r5, [r4]
    cmp r5, #5
    blo wait
    movs r1, #0
    str r1, [r0]
    ldr r6, [r0]                    @ COUNTFLAG is set ...
    ldr r7, [r0]                    @ ... and cleared by reading it
    movs r1, #9                     @ now without interrupt: poll COUNTFLAG
    str r1, [r0, #4]
    str r1, [r0, #8]                @ any write clears the counter
    movs r1, #5
    str r1, [r0]
    movs r2, #0
poll:
    adds r2, #1
    ldr r1, [r0]
    lsrs r1, r1, #17                @ COUNTFLAG to the carry
    bcc poll
    mov r8, r2
    ldr r1, [r0, #12]               @ SYST_CALIB
    mov r9, r1
    EXIT r5
systick:
    ldr r0, =ticks
    ldr r1, [r0]
    adds r1, #1
    str r1, [r0]
    bx lr
    .bss
ticks: .space 4
""")
    cpu, entries, clock = machine.cores[0], [], {}

    def trace(core, pc, text):
        if pc == elf.symbol("systick"):
            entries.append(cpu.cycles)
        elif pc == elf.symbol("enable"):
            clock['enable'] = cpu.cycles
    machine.trace = trace
    finish(group, "systick", machine, console)
    group.equal(machine.exit_code, 5, "systick: five interrupts were counted")
    group.equal(entries[0] - clock['enable'], 101, "systick: first handler instruction 100 clocks after the enable")
    group.equal([b - a for a, b in zip(entries, entries[1:])], [100] * 4, "systick: period is reload + 1 clocks")
    group.equal((cpu.regs[10], cpu.regs[11]), (99, 98), "systick: SYST_CVR reloads on the first clock, then counts down")
    group.equal((cpu.regs[6], cpu.regs[7]), (0x10004, 4), "systick: COUNTFLAG is set by the wrap and cleared by the read; "
                "CLKSOURCE (bit 2) reads as one, although 0 was written, because there is no reference clock")
    group.equal(cpu.regs[8], 3, "systick: with reload 9 (10 clocks) the third poll, 11 clocks after the enable, sees COUNTFLAG")
    group.equal(cpu.regs[9], 0x80000000, "systick: SYST_CALIB reports no reference clock")
    group.equal(cpu.pending, 0, "systick: no interrupt is pended without TICKINT")


def test_irq(group, out):
    """External interrupts: NVIC_ISPR, a disabled pending interrupt, NVIC_ICPR, cpu.set_pending()."""
    machine, elf, console = start(out, "irq", """
reset:
    ldr r4, =NVIC_ISER
    movs r1, #1 << 3 | 1 << 5
    str r1, [r4]
    ldr r0, =NVIC_ISPR
    movs r1, #1 << 3
    str r1, [r0]                    @ IRQ3 is enabled: its handler runs now
    PUT 'a'
    movs r1, #1 << 7
    str r1, [r0]                    @ IRQ7 is disabled: it only becomes pending
    PUT 'b'
    ldr r2, [r0]
    ldr r3, =ICSR
    ldr r3, [r3]
    str r1, [r4]                    @ enabling IRQ7 lets it in
    PUT 'c'
    ldr r1, =1 << 9
    str r1, [r0]                    @ IRQ9: pend, clear, enable - no handler
    ldr r5, =NVIC_ICPR
    str r1, [r5]
    str r1, [r4]
    PUT 'd'
    ldr r6, [r4]
    movs r1, #1 << 3
    ldr r5, =NVIC_ICER
    str r1, [r5]                    @ IRQ3 disabled again: pending it has no effect
    str r1, [r0]
    PUT 'x'
    ldr r1, [r5]
    mov r8, r1
wait:                               @ IRQ5 is pended from outside
    ldr r1, =flag
    ldr r1, [r1]
    cmp r1, #0
    beq wait
    PUT 'e'
    EXIT
irq3:
    PUT '3'
    bx lr
irq5:
    PUT '5'
    mrs r7, ipsr
    ldr r0, =flag
    str r7, [r0]
    bx lr
irq7:
    PUT '7'
    bx lr
irq9:
    PUT '9'
    bx lr
    .bss
flag: .space 4
""")
    cpu = machine.cores[0]
    group.equal(machine.run(2000, until=elf.symbol("wait")), 'until', "irq: reaches the wait loop")
    group.equal(console.text, "3ab7cdx", "irq: IRQ3 at once, IRQ7 when enabled, IRQ9 never, IRQ3 not after NVIC_ICER")
    group.equal(cpu.regs[2], 1 << 7, "irq: NVIC_ISPR shows the pending disabled interrupt")
    group.equal(cpu.regs[3], 1 << 22, "irq: ICSR.ISRPENDING is set, VECTPENDING is 0 while it is disabled")
    group.equal((cpu.regs[6], cpu.regs[8]), (1 << 3 | 1 << 5 | 1 << 7 | 1 << 9, 1 << 5 | 1 << 7 | 1 << 9),
                "irq: NVIC_ISER and NVIC_ICER read the enabled set")
    group.equal(machine.run(500), 'max_steps', "irq: the program waits for IRQ5")
    cpu.set_pending(5)
    finish(group, "irq", machine, console, "3ab7cdx5e")
    group.equal(cpu.regs[7], 16 + 5, "irq: IPSR in the handler of IRQ5")
    cpu.set_pending(6)
    cpu.clear_pending(6)
    cpu.clear_pending(3)
    group.equal(cpu.pending, 0, "irq: clear_pending() undoes set_pending()")
    for method in (cpu.set_pending, cpu.clear_pending):
        for number in (-20, -13, 32):
            group.raises(lambda: method(number), "there is no interrupt", f"irq: {method.__name__}({number})")


def test_priority(group, out):
    """Preemption by a higher priority, none at equal priority, order of pending interrupts."""
    machine, elf, console = start(out, "priority", """
reset:
    ldr r0, =NVIC_IPR0
    ldr r1, =0xC0804080             @ IRQ0 0x80, IRQ1 0x40, IRQ2 0x80, IRQ3 0xC0
    str r1, [r0]
    ldr r1, =0x00004040             @ IRQ4 and IRQ5 0x40
    str r1, [r0, #4]
    ldr r1, =0xFFFFFFFF
    str r1, [r0, #8]
    ldr r7, [r0, #8]                @ only two priority bits exist
    ldr r0, =NVIC_ISER
    movs r1, #0x3F
    str r1, [r0]
    ldr r0, =NVIC_ISPR
    movs r1, #1
    str r1, [r0]                    @ IRQ0
    PUT 'T'
    movs r1, #0x30
    str r1, [r0]                    @ IRQ4 and IRQ5 at once: the lower number first
    PUT 'U'
    EXIT
irq0:
    PUT '0'
    ldr r0, =NVIC_ISPR
    movs r1, #2
    str r1, [r0]                    @ IRQ1 has a higher priority: it preempts
    PUT 'a'
    movs r1, #4
    str r1, [r0]                    @ IRQ2 has the same priority: it waits
    PUT 'b'
    bx lr
irq1:
    PUT '1'
    mov r6, lr
    ldr r0, =NVIC_ISPR
    movs r1, #8
    str r1, [r0]                    @ IRQ3 has the lowest priority: it waits for all others
    ldr r0, =ICSR
    ldr r5, [r0]
    PUT 'x'
    bx lr
irq2:
    PUT '2'
    bx lr
irq3:
    PUT '3'
    bx lr
irq4:
    PUT '4'
    bx lr
irq5:
    PUT '5'
    bx lr
""")
    cpu = machine.cores[0]
    finish(group, "priority", machine, console, "01xab23T45U")
    group.equal(cpu.regs[6], 0xFFFFFFF1, "priority: EXC_RETURN of a nested handler returns to handler mode")
    group.equal(cpu.regs[5], 0x00413011, "priority: ICSR in IRQ1: ISRPENDING, VECTPENDING 19 (IRQ3), VECTACTIVE 17")
    group.equal(cpu.regs[7], 0xC0C0C0C0, "priority: NVIC_IPR keeps bits 7:6 of each byte")


def test_primask(group, out):
    """PRIMASK holds interrupts off; WFI wakes for a masked interrupt; real sleep until SysTick."""
    machine, elf, console = start(out, "primask", """
reset:
    ldr r0, =NVIC_ISER
    movs r1, #1
    str r1, [r0]
    cpsid i
    ldr r0, =NVIC_ISPR
    str r1, [r0]                    @ pending, but masked
    PUT 'm'
    wfi                             @ does not sleep: the pending interrupt would be taken but for PRIMASK
    PUT 'w'
    cpsie i                         @ taken here
    PUT 'e'
    SYSTICK 50
sleep1:
    wfi                             @ sleeps until the tick; the handler runs first
    PUT 'k'
    cpsid i
sleep2:
    wfi                             @ sleeps; the tick wakes the core, but the handler has to wait
    PUT 'W'
    cpsie i
    PUT 'E'
    movs r1, #0
    str r1, [r0]
    cpsid i
sleep3:
    wfi                             @ nothing can wake the core any more
    PUT '!'
    EXIT
irq0:
    PUT 'I'
    bx lr
systick:
    PUT 't'
    bx lr
""")
    cpu = machine.cores[0]
    group.equal(machine.run(5000, until=lambda m: m.cores[0].sleeping), 'until', "primask: the core goes to sleep")
    group.equal((console.text, cpu.pc, cpu.sleeping), ("mwIe", elf.symbol("sleep1") + 2, 'wfi'),
                "primask: masked interrupt, WFI falls through, handler after CPSIE, then asleep in the first real WFI")
    steps, cycles = cpu.steps, cpu.cycles
    group.equal(machine.run(5000), 'idle', "primask: the run ends when the core sleeps and nothing is scheduled")
    group.equal(console.text, "mwIetkWtE", "primask: tick handler before 'k'; after 'W' only once CPSIE is executed")
    group.equal((cpu.sleeping, cpu.pc), ('wfi', elf.symbol("sleep3") + 2), "primask: asleep in the last WFI")
    group.check(cpu.cycles - cycles > cpu.steps - steps + 40, "primask: the clock runs on while the core sleeps "
                f"({cpu.cycles - cycles} clocks, {cpu.steps - steps} instructions)")
    cpu.set_pending(0)                      # IRQ0 is enabled: it wakes the core although PRIMASK is set
                                            # IRQ0이 활성화돼 있어 PRIMASK가 설정돼 있어도 코어를 깨운다.
    finish(group, "primask", machine, console, "mwIetkWtE!")


def test_stacks(group, out):
    """Exception entry and return on MSP and PSP, with and without the 8-byte alignment padding."""
    machine, elf, console = start(out, "stacks", """
    .equ PSP_TOP, 0x20001000
reset:
    svc #1                          @ main stack, aligned
    sub sp, #4
    svc #2                          @ main stack, 4 mod 8
    mov r4, sp
    add sp, #4
    ldr r0, =PSP_TOP
    msr psp, r0
    movs r0, #2
    msr control, r0                 @ thread mode now uses the process stack
    isb
    svc #3                          @ process stack, aligned
    sub sp, #4
    svc #4                          @ process stack, 4 mod 8
    mov r5, sp
    add sp, #4
    mrs r6, control
    mrs r7, msp
    EXIT
svcall:
    mov r0, sp                      @ the frame is on the main stack ...
    mov r1, lr
    lsrs r1, r1, #3                 @ ... unless bit 2 of EXC_RETURN says process stack
    bcc 1f
    mrs r0, psp
1:  ldr r1, [r0, #24]
    subs r1, #2
    ldrb r1, [r1]                   @ SVC number 1..4
    lsls r1, r1, #4
    ldr r2, =records - 16
    adds r2, r2, r1
    mov r3, lr
    str r3, [r2, #0]
    str r0, [r2, #4]
    ldr r3, [r0, #28]
    str r3, [r2, #8]
    mov r3, sp
    str r3, [r2, #12]
    bx lr
    .bss
records: .space 64                  @ per SVC: EXC_RETURN, frame address, stacked xPSR, MSP in the handler
""")
    cpu = machine.cores[0]
    finish(group, "stacks", machine, console)
    records = [[machine.read32(elf.symbol("records") + 16 * i + 4 * j) for j in range(4)] for i in range(4)]
    for i, (exc_return, frame, msp, padded, why) in enumerate((
            (0xFFFFFFF9, 0x20001FE0, 0x20001FE0, 0, "MSP 0x20002000: frame 32 bytes below"),
            (0xFFFFFFF9, 0x20001FD8, 0x20001FD8, 1, "MSP 0x20001FFC: 4 bytes of padding, xPSR bit 9 set"),
            (0xFFFFFFFD, 0x20000FE0, 0x20002000, 0, "PSP 0x20001000: frame on the process stack, MSP untouched"),
            (0xFFFFFFFD, 0x20000FD8, 0x20002000, 1, "PSP 0x20000FFC: padding on the process stack"))):
        got = records[i]
        group.equal((got[0], got[1], got[3], got[2] >> 9 & 1, got[2] >> 24 & 1, got[2] & 0x3F),
                    (exc_return, frame, msp, padded, 1, 0), f"stacks: svc #{i + 1}, {why}")
    group.equal(cpu.regs[4], 0x20001FFC, "stacks: return removes the padding again (main stack)")
    group.equal(cpu.regs[5], 0x20000FFC, "stacks: return removes the padding again (process stack)")
    group.equal((cpu.regs[6], cpu.regs[7], cpu.psp), (2, STACK_TOP, 0x20001000), "stacks: CONTROL.SPSEL, MSP and PSP at the end")


SWITCH_LOOPS_A, SWITCH_LOOPS_B = 400, 500


def test_context_switch(group, out):
    """Two threads on process stacks, preempted by SysTick and switched by PendSV (ARMv6-M style:
    r8-r11 are saved through the low registers)."""
    machine, elf, console = start(out, "switch", f"""
    .equ STACK_A, 0x20001000
    .equ STACK_B, 0x20001800
reset:
    ldr r0, =STACK_B - 64           @ thread B starts from a hand-made context: r4-r11, then the frame
    ldr r1, =tcb_b
    str r0, [r1]
    ldr r1, =thread_b + 1           @ bit 0 of a stacked PC is ignored
    str r1, [r0, #56]
    ldr r1, =0x01000000             @ xPSR: only the T bit
    str r1, [r0, #60]
    ldr r1, =current
    ldr r0, =tcb_a
    str r0, [r1]
    ldr r0, =SHPR3
    ldr r1, =0x00C00000             @ PendSV at the lowest priority, SysTick at the highest
    str r1, [r0]
    ldr r0, =STACK_A
    msr psp, r0
    movs r0, #2
    msr control, r0
    isb
    SYSTICK 211
    b thread_a
    .ltorg

systick:
    ldr r0, =ICSR
    ldr r1, =PENDSVSET
    str r1, [r0]
    bx lr

pendsv:
    mrs r0, psp
    subs r0, #32
    stmia r0!, {{r4-r7}}
    mov r4, r8
    mov r5, r9
    mov r6, r10
    mov r7, r11
    stmia r0!, {{r4-r7}}
    subs r0, #32
    ldr r2, =current
    ldr r1, [r2]
    str r0, [r1]                    @ current->sp = context of the thread that was running
    ldr r3, =tcb_a
    cmp r1, r3
    bne 1f
    ldr r3, =tcb_b
1:  str r3, [r2]                    @ current = the other thread
    ldr r1, =switches
    ldr r0, [r1]
    adds r0, #1
    str r0, [r1]
    ldr r0, [r3]
    adds r0, #16
    ldmia r0!, {{r4-r7}}
    mov r8, r4
    mov r9, r5
    mov r10, r6
    mov r11, r7
    msr psp, r0                     @ the hardware frame of the thread to run
    subs r0, #32
    ldmia r0!, {{r4-r7}}
    bx lr
    .ltorg

thread_a:                           @ sum of 1..n in r5, constants in r8-r11
    ldr r0, =0xA8A8A8A8
    mov r8, r0
    ldr r0, =0xA9A9A9A9
    mov r9, r0
    ldr r0, =0xAAAAAAAA
    mov r10, r0
    ldr r0, =0xABABABAB
    mov r11, r0
    movs r4, #0
    movs r5, #0
    ldr r7, ={SWITCH_LOOPS_A}
    ldr r6, =0xA8A8A8A8
1:  adds r4, #1
    adds r5, r5, r4
    cmp r8, r6                      @ a high register is checked on every turn
    bne bad
    cmp r4, r7
    bne 1b
    ldr r0, =result_a
    str r5, [r0]
    mov r1, r9
    str r1, [r0, #4]
    mov r1, r10
    str r1, [r0, #8]
    mov r1, r11
    str r1, [r0, #12]
    movs r1, #1
    str r1, [r0, #16]
    b join

thread_b:                           @ Fibonacci numbers in r8 and r9
    ldr r4, ={SWITCH_LOOPS_B}
    movs r0, #1
    mov r8, r0
    movs r0, #0
    mov r9, r0
1:  mov r0, r8
    mov r1, r9
    adds r2, r0, r1
    mov r9, r0
    mov r8, r2
    subs r4, #1
    bne 1b
    ldr r0, =result_b
    mov r1, r8
    str r1, [r0]
    movs r1, #1
    str r1, [r0, #4]

join:                               @ both threads end here and wait for each other
    ldr r0, =result_a
    ldr r1, [r0, #16]
    ldr r0, =result_b
    ldr r2, [r0, #4]
    tst r1, r2
    beq join
    movs r0, #0
    EXIT
bad:
    movs r0, #1
    EXIT
    .bss
tcb_a: .space 4
tcb_b: .space 4
current: .space 4
switches: .space 4
result_a: .space 20
result_b: .space 8
""")
    finish(group, "context switch", machine, console, steps=200000)
    word = lambda name, index=0: machine.read32(elf.symbol(name) + 4 * index)  # noqa: E731
    fib = [1, 0]
    for _ in range(SWITCH_LOOPS_B):
        fib = [(fib[0] + fib[1]) & 0xFFFFFFFF, fib[0]]
    group.equal(machine.exit_code, 0, "context switch: r8 of thread A was intact on every turn")
    group.equal(word("result_a"), SWITCH_LOOPS_A * (SWITCH_LOOPS_A + 1) // 2, "context switch: thread A's sum")
    group.equal([word("result_a", i) for i in (1, 2, 3)], [0xA9A9A9A9, 0xAAAAAAAA, 0xABABABAB],
                "context switch: thread A's r9-r11 survive every switch")
    group.equal(word("result_b"), fib[0], "context switch: thread B's Fibonacci number")
    group.check(word("switches") >= 20, f"context switch: the threads were switched often ({word('switches')} times)")


def test_faults(group, out):
    """HardFault for bus errors, alignment, undefined instructions, SVC escalation, BKPT, a lost T bit and
    an unreachable PC; the handler logs the stacked PC and repairs the frame."""
    machine, elf, console = start(out, "faults", """
reset:
    ldr r4, =0x11111111
    mov r1, r4
    ldr r0, =0x20000101
f1: ldr r1, [r0]                    @ word read at an odd address
    ldr r0, =0x20000102
f2: str r1, [r0]                    @ word write at 2 mod 4
    ldr r0, =0x20000101
f3: ldrh r1, [r0]
f4: strh r1, [r0]
    ldr r0, =0x80000000             @ nothing is mapped there
f5: ldr r1, [r0]
f6: strb r1, [r0]
    ldr r0, =0x00000100             @ ROM
f7: str r1, [r0]
    ldr r0, =0x00030000             @ ROM again, on a page that holds no code
f16: strb r1, [r0]
f8: udf #1
f9: .inst.w 0xf7f0a000              @ UDF.W
    cpsid i
    svc #5                          @ SVCall cannot be taken with PRIMASK set
f10: nop                            @ the stacked PC is already here, so the handler skips this instruction
    cpsie i
f11: bkpt #7
    ldr r0, =f12                    @ bit 0 clear
    bx r0
    nop
f12: mov r5, r1                     @ first reached with the T bit clear
    ldr r0, =f13
    blx r0
    nop
f13: ldr r0, =f14
    push {r0}
    pop {pc}
    nop
f14: ldr r0, =0x30000001
    blx r0                          @ a Thumb address, but nothing is there
after_call:
    mov r6, r1
    ldr r0, =count
    ldr r0, [r0]
    EXIT
hardfault:
    mov r0, sp
    ldr r1, [r0, #24]               @ stacked PC
    ldr r2, =count
    ldr r3, [r2]
    adds r3, #1
    str r3, [r2]
    lsls r3, r3, #3
    ldr r2, =log - 8
    adds r2, r2, r3
    str r1, [r2]                    @ log: stacked PC and stacked xPSR
    ldr r3, [r0, #28]
    str r3, [r2, #4]
    lsrs r2, r3, #25                @ T bit to the carry
    bcs 1f
    ldr r2, =0x01000000             @ T bit lost: set it and run the same instruction again
    orrs r3, r2
    str r3, [r0, #28]
    bx lr
1:  ldr r2, =0x30000000
    cmp r1, r2
    bne 2f
    ldr r1, [r0, #20]               @ PC is unreachable: resume at the stacked LR
    lsrs r1, r1, #1
    lsls r1, r1, #1
    str r1, [r0, #24]
    bx lr
2:  ldrh r2, [r1]                   @ skip the instruction: 4 bytes if it starts with 0b11101 or higher
    adds r1, #2
    ldr r3, =0xE800
    cmp r2, r3
    blo 3f
    adds r1, #2
3:  str r1, [r0, #24]
    bx lr
    .bss
count: .space 4
log: .space 8 * 20
""")
    cpu = machine.cores[0]
    finish(group, "faults", machine, console)
    expected = [(elf.symbol(f"f{i}"), 1) for i in (1, 2, 3, 4, 5, 6, 7, 16, 8, 9, 10, 11)] + \
               [(elf.symbol(f"f{i}"), 0) for i in range(12, 15)] + [(0x30000000, 1)]
    names = ("unaligned word read", "unaligned word write", "unaligned halfword read", "unaligned halfword write",
             "read of unmapped memory", "write to unmapped memory", "write to ROM", "write to unused ROM", "UDF", "UDF.W",
             "SVC with PRIMASK set", "BKPT", "BX to an even address", "BLX to an even address", "POP of an even PC",
             "call of unmapped memory")
    group.equal(machine.exit_code, len(expected), "faults: every faulting instruction reached the handler once")
    for i, ((pc, thumb), name) in enumerate(zip(expected, names)):
        log = machine.read32(elf.symbol("log") + 8 * i), machine.read32(elf.symbol("log") + 8 * i + 4) >> 24 & 1
        group.equal(log, (pc, thumb), f"faults: {name}: stacked PC and T bit")
    group.equal((cpu.regs[5], cpu.regs[6]), (0x11111111, 0x11111111), "faults: a faulting load leaves its register alone")
    group.equal((machine.read32(0x20000100), machine.read8(0x30000)), (0, 0xFF), "faults: a faulting store writes nothing")
    group.check("0x30000000" in cpu.fault_reason, f"faults: fault_reason names the last fault ({cpu.fault_reason})")


def test_lockup(group, out):
    """A fault that cannot be handled stops the simulation with a report."""
    def lockup(name, body, why, prepare=None, ncores=1, report=("core 0",)):
        machine, elf, console = start(out, "lockup_" + name, body, ncores=ncores)
        if prepare:
            prepare(machine)
        error = group.raises(lambda: machine.run(1000), "lockup:", f"lockup: {why}")
        for part in report:
            group.check(error and part in error.report, f"lockup: {why}: the report contains {part!r}")

    lockup("handler", """
reset:
    ldr r0, =0x12345678
    udf #0
hardfault:
    movs r1, #1
faulting:
    udf #1                          @ a fault inside the HardFault handler
""", "fault in the HardFault handler", ncores=2, report=(
        "core 0", "UDF #1", "r0  = 12345678", "HardFault", "pc is in faulting", "last executed instructions",
        "udf #0", "movs r1, #1", "core 1: pc = ", "(faulting), HardFault, running"))
    lockup("vector", """
reset:
    udf #0
    .equ hardfault, even - 1        @ the vector table adds 1: the HardFault vector is even
    .balign 4
even:
    b .
""", "HardFault vector without the T bit")
    lockup("stack", """
reset:
    ldr r0, =0x30000000
    mov sp, r0                      @ the main stack is not memory
    udf #0
hardfault:                          @ runs all the same (B1.5.11) ...
    push {r0}                       @ ... but has no stack
    b .
""", "HardFault handler without a stack", report=("(stacking for HardFault)", "pc is in hardfault"))
    lockup("nmi", """
reset:
    b .
nmi:
    udf #2
hardfault:
    b .
""", "fault in the NMI handler", prepare=lambda machine: machine.cores[0].set_pending(-14))
    lockup("unstack", """
reset:
    udf #0
hardfault:
    ldr r0, =ICSR
    ldr r1, =1 << 31
    str r1, [r0]                    @ the NMI preempts the HardFault handler ...
    b .
nmi:
    ldr r0, =0x30000000
    mov sp, r0
    bx lr                           @ ... and cannot return to it
""", "unstacking fault on the return from NMI to HardFault", report=("while unstacking",))

    # A fault while pushing the frame of an interrupt is a HardFault on the main stack, not a lockup.
    # 인터럽트 프레임을 스택에 쌓다가 결함이 나면 잠기지 않고 메인 스택에서 HardFault가 발생한다.
    machine, elf, console = start(out, "derived", """
    .equ GOOD, 0x20001000
reset:
    ldr r0, =NVIC_ISER
    movs r1, #1
    str r1, [r0]
    ldr r0, =GOOD - 32              @ a frame for the HardFault handler to return to
    ldr r1, =recovered
    str r1, [r0, #24]
    ldr r1, =0x01000000
    str r1, [r0, #28]
    ldr r0, =0x30000100             @ the process stack is not memory
    msr psp, r0
    movs r0, #2
    msr control, r0
    isb
    ldr r0, =NVIC_ISPR
    movs r1, #1
    str r1, [r0]                    @ IRQ0: its frame cannot be pushed
    PUT '?'
recovered:
    PUT 'r'
    svc #0                          @ the handler breaks the process stack: the return cannot pop the frame
    PUT '?'
recovered2:
    PUT 'R'
    EXIT
hardfault:
    PUT 'H'
    mov r4, lr
    ldr r0, =GOOD - 32
    msr psp, r0                     @ repair the process stack and return to the prepared frame
    ldr r0, =count
    ldr r1, [r0]
    adds r1, #1
    str r1, [r0]
    cmp r1, #2
    bne 1f
    ldr r0, =GOOD - 32
    ldr r1, =recovered2
    str r1, [r0, #24]
1:  bx lr
irq0:
    PUT 'I'
    bx lr
svcall:
    PUT 'S'
    ldr r0, =0x30000100
    msr psp, r0
    bx lr
    .bss
count: .space 4
""")
    finish(group, "derived fault", machine, console, "HIrSHR")
    group.equal(machine.cores[0].regs[4], 0xFFFFFFFD, "derived fault: the HardFault handler sees the EXC_RETURN of the thread")
    group.check("unstacking" in machine.cores[0].fault_reason, f"derived fault: fault_reason: {machine.cores[0].fault_reason}")

    # The same for an NMI: it has the higher priority, so the HardFault waits until its handler returns.
    # NMI도 같다. NMI의 우선순위가 더 높아 그 핸들러가 반환할 때까지 HardFault가 기다린다.
    machine, elf, console = start(out, "derived_nmi", """
    .equ GOOD, 0x20001000
reset:
    ldr r0, =0x30000100             @ the process stack is not memory
    msr psp, r0
    movs r0, #2
    msr control, r0
    isb
    ldr r0, =ICSR
    ldr r1, =1 << 31
    str r1, [r0]
    b .
nmi:
    PUT 'N'
    ldr r0, =ICSR
    ldr r4, [r0]
    ldr r0, =GOOD - 32              @ from here on a return to the thread would succeed
    msr psp, r0
    ldr r1, =recovered
    str r1, [r0, #24]
    ldr r1, =0x01000000
    str r1, [r0, #28]
    bx lr
hardfault:
    PUT 'H'
    mov r5, lr
    bx lr
recovered:
    PUT 'r'
    EXIT
""")
    finish(group, "derived fault of an NMI", machine, console, "NHr")
    group.equal((machine.cores[0].regs[4], machine.cores[0].regs[5]), (0x00003002, 0xFFFFFFFD),
                "derived fault of an NMI: ICSR in its handler (VECTPENDING 3, VECTACTIVE 2); EXC_RETURN of the HardFault behind it")

    # Exception returns the architecture calls UNPREDICTABLE are simulator errors.
    # 아키텍처가 UNPREDICTABLE로 규정한 예외 반환은 시뮬레이터 오류로 처리한다.
    for name, value, why in (("f1", 0xFFFFFFF1, "return to handler mode without a preempted handler"),
                             ("e9", 0xFFFFFFE9, "EXC_RETURN with bits 27:4 not all ones"),
                             ("f0", 0xF0000000, "the lowest EXC_RETURN value"),
                             ("f5", 0xFFFFFFF5, "reserved EXC_RETURN<3:0>")):
        machine, elf, console = start(out, "badreturn_" + name, f"""
reset:
    svc #0
    b .
svcall:
    ldr r0, ={value:#x}
    bx r0
""")
        group.raises(lambda: machine.run(100), "UNPREDICTABLE exception return", f"exception return: {why}")
    machine, elf, console = start(out, "badreturn_inactive", """
reset:
    ldr r0, =NVIC_IPR0
    movs r1, #0x80
    str r1, [r0]
    ldr r0, =NVIC_ISER
    movs r1, #3
    str r1, [r0]
    ldr r0, =NVIC_ISPR
    movs r1, #1
    str r1, [r0]
    b .
irq0:
    ldr r0, =NVIC_ISPR
    movs r1, #2
    str r1, [r0]
    bx lr
irq1:                               @ lets IRQ0 continue as if it were IRQ4
    ldr r0, =0x01000014
    str r0, [sp, #28]
    bx lr
""")
    group.raises(lambda: machine.run(100), "UNPREDICTABLE exception return from IRQ4",
                 "exception return: from an exception that is not active")
    machine, elf, console = start(out, "badreturn_ipsr", """
reset:
    svc #0
    b .
svcall:
    ldr r0, =0x0100000B
    str r0, [sp, #28]               @ the thread would continue with the IPSR of a handler
    bx lr
""")
    group.raises(lambda: machine.run(100), "with IPSR 11", "exception return: IPSR not 0 in a thread frame")

    machine, elf, console = start(out, "thread_return", """
reset:
    ldr r0, =0xFFFFFFF9             @ in thread mode this is only an address
    bx r0
hardfault:
    ldr r4, [sp, #24]
    ldr r5, [sp, #28]
    EXIT r4
""")
    finish(group, "EXC_RETURN in thread mode", machine, console)
    group.equal((machine.exit_code, machine.cores[0].regs[5]), (0xFFFFFFF8, 0x01000000),
                "EXC_RETURN value in thread mode: an ordinary branch, which faults on fetch (T bit set)")


def test_system(group, out):
    """NMI, WFE and the event register, SLEEPONEXIT, system registers, reset request, SCS access size."""
    machine, elf, console = start(out, "nmi", """
reset:
    ldr r0, =NVIC_ISER
    movs r1, #1
    str r1, [r0]
    cpsid i
    ldr r0, =ICSR
    ldr r1, =1 << 31                @ NMIPENDSET: PRIMASK does not hold off the NMI
    str r1, [r0]
    PUT 'a'
    cpsie i
    ldr r0, =NVIC_ISPR
    movs r1, #1
    str r1, [r0]
    PUT 'b'
    EXIT
nmi:
    PUT 'N'
    mrs r4, ipsr
    ldr r0, =flag
    ldr r1, [r0, #4]
    adds r1, #1
    str r1, [r0, #4]                @ the first NMI pends another one, which has to wait
    cmp r1, #1
    bne 1f
    ldr r0, =ICSR
    ldr r1, =1 << 31
    str r1, [r0]
    ldr r5, [r0]
    PUT 'n'
1:  bx lr
irq0:
    PUT '('
wait:
    ldr r0, =flag                   @ the NMI comes from outside, into the handler
    ldr r0, [r0]
    cmp r0, #0
    beq wait
    PUT ')'
    bx lr
    .bss
flag: .space 8
""")
    cpu = machine.cores[0]
    group.equal(machine.run(2000, until=elf.symbol("wait")), 'until', "nmi: reaches the interrupt handler")
    cpu.set_pending(-14)
    machine.run(20)
    group.equal(console.text, "NnNa(N", "nmi: taken with PRIMASK set, not nested, and again inside an interrupt handler")
    machine.write32(elf.symbol("flag"), 1)
    finish(group, "nmi", machine, console, "NnNa(N)b")
    group.equal((cpu.regs[4], cpu.regs[5]), (2, 0x80002002), "nmi: IPSR is 2; ICSR: NMIPENDSET, VECTPENDING 2, VECTACTIVE 2")

    machine, elf, console = start(out, "wfe", """
reset:
    SYSTICK 60
    wfe                             @ event register clear: sleeps until the tick
    PUT 'a'
    wfe                             @ exception entry and return set the event register: no sleep
    PUT 'b'
    wfe                             @ now it is clear again
    PUT 'c'
    cpsid i
    wfe                             @ taken exceptions set it again
    PUT 'd'
    ldr r0, =ICSR
    ldr r1, =1 << 25
    str r1, [r0]                    @ PENDSTCLR
    sev
    wfi                             @ sleeps until the next tick, which PRIMASK holds off ...
    wfe                             @ ... and the event of the SEV is still there: no sleep
    str r1, [r0]
    PUT 'D'
    ldr r0, =SCR
    movs r1, #1 << 4                @ SEVONPEND
    str r1, [r0]
    wfe                             @ with PRIMASK set only the new pending state wakes the core
    PUT 'e'
    sev
    wfi                             @ returns at once (SysTick is pending) and leaves the event register alone
    wfe                             @ so this does not sleep
    PUT 'f'
again:
    wfe                             @ SysTick is pending already: another tick is no event
    PUT 'g'
    movs r1, #0
    str r1, [r0]                    @ SEVONPEND off
    ldr r0, =ICSR
    ldr r1, =1 << 25
    str r1, [r0]                    @ PENDSTCLR: the next tick is a new pending state, but no event any more
last:
    wfe
    PUT '?'
    b .
systick:
    PUT 't'
    wfe                             @ the entry has set the event register: no sleep; the return sets it again
    bx lr
""")
    cpu = machine.cores[0]
    group.equal(machine.run(3000), 'max_steps', "wfe: the core sleeps, but SysTick goes on")
    group.equal((console.text, cpu.sleeping, cpu.pc), ("tabtcdDef", 'wfe', elf.symbol("again") + 2),
                "wfe: sleeps only when the event register is clear; SEVONPEND wakes it under PRIMASK")
    cpu.set_pending(0)                      # a disabled interrupt: with SEVONPEND it is an event all the same
                                            # 비활성화한 인터럽트도 SEVONPEND가 설정돼 있으면 이벤트가 된다.
    machine.run(3000)
    group.equal((console.text, cpu.sleeping, cpu.pc, cpu.pending),
                ("tabtcdDefg", 'wfe', elf.symbol("last") + 2, 1 << 15 | 1 << 16),
                "wfe: without SEVONPEND a masked interrupt does not end WFE")

    machine, elf, console = start(out, "sleeponexit", """
reset:
    ldr r0, =SCR
    movs r1, #1 << 1                @ SLEEPONEXIT
    str r1, [r0]
    SYSTICK 40
    wfi
    PUT 'x'                         @ reached only after the handler has cleared SLEEPONEXIT
    EXIT
nmi:
    PUT 'n'
    bx lr
systick:
    PUT 't'
    ldr r0, =ICSR
    ldr r1, =1 << 31
    str r1, [r0]                    @ the NMI returns to this handler: no reason to sleep
    PUT 'u'
    ldr r0, =ticks
    ldr r1, [r0]
    adds r1, #1
    str r1, [r0]
    cmp r1, #3
    bne 1f
    ldr r0, =SCR
    movs r1, #0
    str r1, [r0]
1:  bx lr
    .bss
ticks: .space 4
""")
    finish(group, "sleep on exit", machine, console, "tnutnutnux")

    machine, elf, console = start(out, "registers", """
reset:
    ldr r0, =0xE000ED00
    ldr r4, [r0, #0x00]             @ CPUID
    ldr r5, [r0, #0x0C]             @ AIRCR
    ldr r6, [r0, #0x14]             @ CCR
    ldr r1, =0xFFFFFFFF
    str r1, [r0, #0x1C]
    str r1, [r0, #0x20]
    ldr r7, [r0, #0x1C]             @ SHPR2
    ldr r1, [r0, #0x20]             @ SHPR3
    mov r8, r1
    ldr r1, [r0, #0x08]             @ VTOR: not implemented on a Cortex-M0
    mov r9, r1
    ldr r3, =0xE000ED90
    ldr r1, [r3]                    @ MPU_TYPE: no MPU
    mov r10, r1
    ldr r3, =readback
    ldr r1, =0xFFFFFFFF
    str r1, [r0, #0x10]             @ SCR
    ldr r2, [r0, #0x10]
    str r2, [r3, #0]
    movs r2, #0
    str r2, [r0, #0x10]
    ldr r2, =SYST_CSR
    str r1, [r2, #4]                @ SYST_RVR
    ldr r1, [r2, #4]
    str r1, [r3, #4]
    cpsid i
    ldr r1, =1 << 15
    str r1, [r0, #0x24]             @ SHCSR.SVCALLPENDED
    ldr r1, [r0, #0x24]
    str r1, [r3, #8]
    movs r1, #0
    str r1, [r0, #0x24]
    ldr r1, [r0, #0x24]
    str r1, [r3, #12]
    cpsie i
    ldr r1, [r0, #0x28]             @ no such register in ARMv6-M (CFSR in ARMv7-M)
    str r1, [r3, #16]
    ldr r1, =boots
    ldr r2, [r1]
    adds r2, #1
    str r2, [r1]
    cmp r2, #2
    beq 1f
    ldr r1, =0x05FA0004             @ SYSRESETREQ with the key
    str r1, [r0, #0x0C]
    b .
1:  EXIT r2
    .bss
boots: .space 4
readback: .space 20
""")
    cpu = machine.cores[0]
    group.equal(machine.run(1000), 'sysresetreq', "registers: SYSRESETREQ ends the run when nobody handles it")
    group.equal([cpu.regs[i] for i in range(4, 11)], [0x410CC200, 0xFA050000, 0x208, 0xC0000000, 0xC0C00000, 0, 0],
                "registers: CPUID (Cortex-M0), AIRCR, CCR (STKALIGN, UNALIGN_TRP), SHPR2, SHPR3, VTOR, MPU_TYPE")
    group.equal([machine.read32(elf.symbol("readback") + 4 * i) for i in range(5)], [0x16, 0xFFFFFF, 1 << 15, 0, 0],
                "registers: SCR keeps bits 4, 2, 1; SYST_RVR has 24 bits; SHCSR sets and clears SVCALLPENDED; "
                "a reserved register reads as zero")
    machine.reset()
    machine.write32(elf.symbol("boots"), 0)
    group.raises(lambda: all(machine.step() for _ in range(1000)), "there is no on_sysreset hook",
                 "registers: SYSRESETREQ under step() without a hook is an error")
    machine.on_sysreset = lambda m: m.reset()
    machine.reset()
    machine.write32(elf.symbol("boots"), 0)
    finish(group, "reset request", machine, console)
    group.equal(machine.exit_code, 2, "registers: with a hook SYSRESETREQ resets the machine and the program boots again")

    machine, elf, console = start(out, "nvic_registers", """
reset:
    cpsid i
    ldr r0, =NVIC_IPR0
    ldr r1, =0x00C08040
    str r1, [r0, #0x1C]             @ IPR7
    str r1, [r0, #4]                @ IPR1, and then IPR0: a write must not reach into the next register
    ldr r1, =0xC0804000
    str r1, [r0]
    ldr r4, [r0]
    ldr r5, [r0, #4]
    ldr r6, [r0, #0x1C]
    ldr r0, =SHPR3
    ldr r1, =0x40800000
    str r1, [r0]
    ldr r7, [r0]
    ldr r0, =NVIC_ISER
    movs r1, #1
    str r1, [r0]
    ldr r0, =NVIC_ISPR
    str r1, [r0]                    @ IRQ0 pending, enabled, masked by PRIMASK
    ldr r0, =NVIC_ICPR
    ldr r2, [r0]
    mov r8, r2
    ldr r3, =ICSR
    ldr r2, [r3]
    mov r9, r2
    str r1, [r0]                    @ not pending any more
    ldr r0, =AIRCR
    movs r1, #4
    str r1, [r0]                    @ SYSRESETREQ without the key is ignored
    ldr r1, =0x05FA0000
    str r1, [r0]                    @ the key without SYSRESETREQ does nothing
    ldr r0, =0xE000ED94
    movs r1, #1
    str r1, [r0]                    @ MPU_CTRL.ENABLE on a core without MPU is ignored
    ldr r1, [r0]
    mov r10, r1
    ldr r0, =SYST_CSR
    movs r1, #20
    str r1, [r0, #4]
    movs r1, #5
    str r1, [r0]                    @ SysTick without its interrupt cannot wake the core:
    wfi
    b .
""")
    cpu = machine.cores[0]
    group.equal(machine.run(1000), 'idle', "registers: AIRCR needs key and bit; SysTick without TICKINT wakes nobody")
    group.equal([cpu.regs[i] for i in range(4, 11)], [0xC0804000, 0x00C08040, 0x00C08040, 0x40800000, 1, 1 << 22 | 16 << 12, 0],
                "registers: NVIC_IPR0, IPR1, IPR7, SHPR3, NVIC_ICPR, ICSR (ISRPENDING, VECTPENDING 16), MPU_CTRL without MPU")
    for name, access in (("byte", "strb r1, [r0, #1]"), ("halfword", "ldrh r1, [r0, #2]")):
        machine, elf, console = start(out, "scs_" + name, f"reset:\n    ldr r0, =NVIC_IPR0\n    {access}\n    b .\n")
        group.raises(lambda: machine.run(100), "UNPREDICTABLE", f"scs: {name} access")


def test_execute_never(group, out):
    """The default memory map: which regions may hold code (Cortex-M0+ TRM, table 3-2), whatever is mapped there."""
    machine, elf, console = start(out, "xn", """
reset:
    ldr r5, =table
next:
    ldr r4, [r5]
    cmp r4, #0
    beq done
    movs r6, #0                     @ counts the HardFaults of this address
    blx r4
    blx r4                          @ twice: the refusal must not depend on the decode cache
    str r6, [r5, #4]
    adds r5, #8
    b next
done:
    EXIT
hardfault:
    adds r6, #1
    ldr r0, [sp, #24]
    adds r0, #1
    cmp r0, r4
    bne unexpected                  @ the stacked PC is the address that was called
    ldr r0, [sp, #20]               @ go on at the stacked LR
    subs r0, #1
    str r0, [sp, #24]
    bx lr
    .bss
table: .space 8 * 16                @ address (bit 0 set), number of faults
""")
    code = (0x1FFFFF00, 0x3FFFFF00, 0x60000000, 0x9FFFFF00)
    no_code = (0x40010000, 0x5FFFFF00, 0xA0000000, 0xBFFFFF00, 0xC0000000, 0xDFFFFF00, 0xE0100000, 0xFFFFFF00)
    for i, base in enumerate(code + no_code):
        machine.map_ram(base, 0x100)
        machine.write16(base, 0x4770)       # BX lr
                                            # BX lr 명령
        machine.write32(elf.symbol("table") + 8 * i, base + 1)
    finish(group, "execute never", machine, console)
    group.equal([machine.read32(elf.symbol("table") + 8 * i + 4) for i in range(12)], [0] * 4 + [2] * 8,
                "execute never: code runs below 0x40000000 and from 0x60000000 to 0x9FFFFFFF, nowhere else")


def run(out, quick):
    return harness.run_tests(
        "exceptions", out, test_svc, test_transparency, test_svc_nesting, test_pop_return, test_pendsv, test_systick,
        test_systick_model, test_irq, test_priority, test_primask, test_stacks, test_context_switch, test_faults, test_lockup,
        test_system, test_execute_never)

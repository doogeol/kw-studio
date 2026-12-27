"""Directed cases for rules that Arm DDI 0419E states in its text, each with the place of the rule.

Every case is a complete program.  'check' compares registers at the end (r4-r7 collect the results); 'raises' expects
a simulator error, for behaviour that the manual calls UNPREDICTABLE (which kwemu promises to report) or lockup.
"""
from .world import EmuError, Machine, Report, harness

NAMES = {2: 'nmi', 3: 'hardfault', 11: 'svcall', 14: 'pendsv', 16: 'irq0'}
RAM_SIZE = 0x1040                                 # the vector table at 0x20001000 ends in front of IRQ0
                                                  # 0x20001000의 벡터 테이블은 IRQ0 바로 앞에서 끝난다.
SCRIPT = f"SECTIONS {{ .text 0 : {{ *(.text) }} .last {0x20000000 + RAM_SIZE - 8:#x} : {{ *(.last) }} }}"
CASES = []


def case(name, rule, body, check=None, raises=None, **options):
    CASES.append((name, rule, body, check, raises, options))


def start(out, name, body, options):
    """ROM at 0, RAM at 0x20000000; handlers that the body does not define spin."""
    lines = ["    .syntax unified", "    .cpu cortex-m0", "    .thumb", "    .word 0x20000800, reset + 1"]
    for number in range(2, 48):
        handler = NAMES.get(number)
        lines.append(f"    .word {handler if handler and handler + ':' in body else 'spin'} + 1")
    path = harness.assemble(out, name, "\n".join(lines) + f"\nspin: b spin\n{body}\n    .balign 4\n    .ltorg\n", SCRIPT)
    machine = Machine(1, **options)
    machine.map_rom(0, 0x1000)
    machine.map_ram(0x1FFFFF00, 0x100)
    machine.map_ram(0x20000000, RAM_SIZE)
    elf = machine.load_elf(path)
    machine.reset()
    return machine, elf


UNPRIVILEGED_THREAD = """
reset:
    ldr   r0, =0x20000400
    msr   psp, r0
    movs  r0, #{control}
    msr   control, r0
    isb
"""

case("svc_escalated_in_thread", "B1.5.4 and the note under ReturnAddress() in B1.5.6: an SVCall that is escalated to HardFault "
     "keeps the ReturnAddress() of the SVC, which is NextInstrAddr()", """
reset:
    cpsid i
at_svc:
    svc   #5
after_svc:
    movs  r5, #1
done:
    b     done
hardfault:
    ldr   r4, [sp, #24]
    bx    lr
""", check=lambda elf: {4: elf['after_svc'], 5: 1})

case("svc_escalated_in_svcall", "the same rule, for an SVC inside the SVCall handler", """
reset:
    svc   #0
    movs  r5, #1
done:
    b     done
svcall:
    svc   #1
after_svc:
    movs  r6, #1
    bx    lr
hardfault:
    ldr   r4, [sp, #24]
    bx    lr
""", check=lambda elf: {4: elf['after_svc'], 5: 1, 6: 1})

case("return_to_unprivileged_thread", "B1.5.8, integrity checks, and PopStack(): with CONTROL.nPRIV = 1 a return to thread mode "
     "discards the IPSR field of the stacked xPSR and sets IPSR to 0", UNPRIVILEGED_THREAD.format(control=3) + """
    svc   #0
    mrs   r4, ipsr
    movs  r5, #1
done:
    b     done
svcall:
    mrs   r0, psp
    ldr   r1, [r0, #28]
    movs  r2, #11
    orrs  r1, r2
    str   r1, [r0, #28]
    bx    lr
""", check=lambda elf: {4: 0, 5: 1}, unprivileged=True)

case("unstacking_from_a_bad_main_stack", "B1.5.8, integrity checks: a memory fault while the xPSR is recovered from the main "
     "stack is a lockup at HardFault priority", """
reset:
    svc   #0
done:
    b     done
svcall:
    ldr   r0, =0x30000000
    msr   msp, r0
    bx    lr
hardfault:
    b     hardfault
""", raises="lockup")

case("unstacking_from_a_bad_process_stack", "B1.5.8, integrity checks: from the process stack it is a pending HardFault",
     UNPRIVILEGED_THREAD.format(control=2) + """
    svc   #0
done:
    b     done
svcall:
    ldr   r0, =0x30000000
    msr   psp, r0
    bx    lr
hardfault:
    mov   r4, lr
    mrs   r5, ipsr
    b     done
""", check=lambda elf: {4: 0xFFFFFFFD, 5: 3})

case("vector_of_irq0_unreadable", "table B1-6 and B1.5.11: a fault while reading a vector is a HardFault; only for the vectors of "
     "reset, NMI and HardFault it is a lockup (table B1-7)", """
reset:
    ldr   r0, =0x20001000
    ldr   r1, =hardfault + 1
    str   r1, [r0, #12]
    ldr   r2, =0xE000ED08
    str   r0, [r2]
    ldr   r2, =0xE000E100
    movs  r1, #1
    str   r1, [r2]
    adds  r2, #0xFF
    adds  r2, #1
    str   r1, [r2]
done:
    b     done
hardfault:
    mrs   r5, ipsr
    b     done
""", check=lambda elf: {5: 3}, vtor=True)

case("stacking_fault_on_nmi_entry", "B1.5.11: when the preempted priority is lower than HardFault, a fault while stacking for NMI makes "
     "HardFault pending; NMI has the higher priority and runs first", UNPRIVILEGED_THREAD.format(control=2) + """
    ldr   r1, =0xE000ED04
    movs  r2, #1
    lsls  r2, r2, #31               @ ICSR.NMIPENDSET
    ldr   r0, =0x30000100
    msr   psp, r0
    str   r2, [r1]
done:
    b     done
nmi:
    mrs   r4, ipsr
    bx    lr
hardfault:
    mrs   r5, ipsr
    b     done
""", check=lambda elf: {4: 2, 5: 3})

for text, code in (("MSR, first halfword bit 4", 0xF3908810), ("MSR, second halfword bits 11:8 = 0100", 0xF3808400),
                   ("MSR, second halfword bits 11:8 = 1100", 0xF3808C00), ("MSR, second halfword bit 13", 0xF380A810),
                   ("MRS, first halfword bit 4", 0xF3FF8010), ("MRS, first halfword bits 3:0", 0xF3E08010),
                   ("MRS, second halfword bit 13", 0xF3EFA010), ("DMB, first halfword bits 3:0", 0xF3B08F5F),
                   ("DMB, second halfword bits 11:8", 0xF3BF805F), ("DSB, second halfword bit 13", 0xF3BFAF4F),
                   ("ISB, first halfword bits 3:0", 0xF3B18F6F)):
    case(f"should_be_{code:08x}", f"A5.1.1, D5.1 step 4: a wrong should-be bit ({text}) makes the instruction UNPREDICTABLE, it is "
         "not a different, UNDEFINED one", f"reset:\n    movs r0, #0\n    .inst.w {code:#x}\ndone:\n    b done", raises="UNPREDICTABLE")
case("bx_pc", "A6.7.15: BX with Rm = 15 is UNPREDICTABLE", "reset:\n    bx pc\n    nop\ndone:\n    b done", raises="UNPREDICTABLE")

case("exc_return_by_mov", "B1.5.8, note: written to the PC by any other instruction than BX and POP, an EXC_RETURN value is an "
     "address, and that address is execute-never", """
reset:
    svc   #0
done:
    b     done
svcall:
    mov   pc, lr
hardfault:
    ldr   r4, [sp, #24]
    ldr   r5, [sp, #28]
    lsls  r5, r5, #26
    b     done
""", check=lambda elf: {4: 0xFFFFFFF8, 5: 11 << 26})

case("exc_return_in_thread_mode", "B1.5.8, note: in thread mode an EXC_RETURN value is an address, also for POP", """
reset:
    ldr   r0, =0xFFFFFFF9
    push  {r0}
    pop   {pc}
done:
    b     done
hardfault:
    ldr   r4, [sp, #24]
    b     done
""", check=lambda elf: {4: 0xFFFFFFF8})

case("wide_instruction_at_the_end_of_memory", "B1.5.6, ReturnAddress(): a fetch fault of the second halfword belongs to the "
     "instruction, whose address is stacked; the instructions before it still run", """
reset:
    ldr   r0, =last_code + 1
    bx    r0
done:
    b     done
hardfault:
    ldr   r5, [sp, #24]
    b     done
    .section .last, "ax"
last_code:
    movs  r4, #1
    movs  r6, #2
    nop
wide:
    .inst.n 0xF000                  @ first half of a BL; the memory ends here
    .text
""", check=lambda elf: {4: 1, 5: elf['wide'], 6: 2})

case("abandoned_multiple_access", "B1.5.10: an abandoned STM, LDM or POP restores its base register, also when the base is in the "
     "list and was loaded already", """
reset:
    ldr   r0, =0x20001038           @ two words before the end of memory
    movs  r1, #0x11
    movs  r2, #0x22
    movs  r3, #0x33
    movs  r7, #0
    stmia r0!, {r1, r2, r3}
    mov   r4, r0
    ldmia r0, {r0, r1, r2}
    mov   r5, r0
    mov   r8, sp
    mov   sp, r0
    pop   {r1, r2, r3}
    mov   r6, sp
    mov   sp, r8
done:
    b     done
hardfault:                          @ skip the instruction
    adds  r7, #1
    ldr   r0, [sp, #24]
    adds  r0, #2
    str   r0, [sp, #24]
    bx    lr
""", check=lambda elf: {4: 0x20001038, 5: 0x20001038, 6: 0x20001038, 7: 3})


case("unaligned_stack_pointer", "the pseudo-code of B1.4.7 and of MSR drops bits 1:0 of a value written to SP (while A5.1.3 calls it "
     "UNPREDICTABLE; the README names this choice)", """
reset:
    ldr   r0, =0x20000407
    mov   sp, r0
    mov   r4, sp
    msr   psp, r0
    mrs   r5, psp
done:
    b     done
""", check=lambda elf: {4: 0x20000404, 5: 0x20000404})

case("multiple_access_across_512_mb", "B3.1: a multi-word access that crosses a 0.5 GB boundary is UNPREDICTABLE", """
reset:
    ldr   r0, =0x1FFFFFFC
    stmia r0!, {r1, r2}
    mov   r4, r0
done:
    b     done
""", raises="UNPREDICTABLE")


def run(out, quick, seed=1):
    report = Report("rules from the text of the manual")
    for name, rule, body, check, raises, options in CASES:
        machine, elf = start(out, name, body, options)
        cpu = machine.cores[0]
        report.checks += 1
        try:
            reason = machine.run(500, until=elf.symbol('done'))
            got = f"{reason}, IPSR {cpu.ipsr}, r4 = {cpu.regs[4]:#x}, r5 = {cpu.regs[5]:#x}, last fault: {cpu.fault_reason}"
            failed = raises is not None
            if check:
                symbols = {key: value & ~1 for key, value in elf.symbols.items()}
                want = check(symbols)
                failed = reason != 'until' or any(cpu.regs[r] != value for r, value in want.items())
                got = f"{reason}, " + ', '.join(f"r{r} = {cpu.regs[r]:#x}, expected {value:#x}" for r, value in want.items())
        except EmuError as error:
            got, failed = f"EmuError: {error.reason}", raises is None or raises not in error.reason
        if failed:
            report.mismatch(name, f"{rule}.  Got {got}" + (f"; expected an error with '{raises}'" if raises else ''))
    return [report]

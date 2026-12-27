"""Directed machine-code tests of the exception model; every expectation names its place in DDI 0419E, or in the
Cortex-M0 Devices Generic User Guide, DUI 0497A, where the architecture leaves a choice to the core."""
from .support import LOG, M32, RAM, STACK_TOP, UNMAPPED, Checks, EmuError, Machine, Rig, assemble, program

PSP = """
    LI r0, {psp}                    @ thread mode on the process stack
    msr psp, r0
    movs r0, #2
    msr control, r0
    isb
"""
STATE = """
    mov r0, lr                      @ log EXC_RETURN and IPSR
    OUT r0
    mrs r0, ipsr
    OUT r0
"""


def rig_for(out, name, body, handlers, **options):
    return Rig(assemble(out, name, program(body, handlers)), **options)


def test_reset(checks, out):
    """B1.5.5 TakeReset(); B1.4.2: with bit 0 of the reset vector clear the first instruction takes a HardFault."""
    rig = rig_for(out, "reset", """
reset:
    nop
hardfault:
    ldr r4, [sp, #24]
    ldr r5, [sp, #28]
    mov r6, lr
    mrs r7, ipsr
    EXIT
""", {'hardfault'})
    cpu, machine = rig.cpu, rig.machine
    checks.equal((cpu.msp, cpu.primask, cpu.control, cpu.xpsr & 0x0100003F, cpu.pc), (STACK_TOP, 0, 0, 1 << 24, rig.sym('reset')),
                 "reset", "MSP, PRIMASK, CONTROL, T and IPSR, PC after reset")
    machine.write32(4, rig.sym('reset'))
    machine.write32(0, STACK_TOP | 3)
    machine.reset()
    checks.equal(cpu.msp, STACK_TOP, "reset-sp", "bits 1:0 of the initial MSP are dropped")
    reason = rig.run()
    checks.equal((reason, cpu.regs[4], cpu.regs[5] >> 24, cpu.regs[6], cpu.regs[7]), ('done', rig.sym('reset'), 0, 0xFFFFFFF9, 3),
                 "reset-even", "even reset vector: HardFault, stacked PC = reset handler, stacked T = 0, EXC_RETURN")


def test_return_address(checks, out):
    """B1.5.6 ReturnAddress(): the next instruction for SVC and interrupts, this instruction for faults."""
    causes = {                                    # name: (code, label whose address has to be stacked)
        'svc': ("here: svc #1\nnext:", 'next'),
        'pendsv': ("    LI r0, ICSR\n    LI r1, 1<<28\nhere: str r1, [r0]\nnext:", 'next'),
        'systick': ("    LI r0, ICSR\n    LI r1, 1<<26\nhere: str r1, [r0]\nnext:", 'next'),
        'nmi': ("    LI r0, ICSR\n    LI r1, 1<<31\nhere: str r1, [r0]\nnext:", 'next'),
        'irq': ("    WRITE NVIC_ISER, 1\n    LI r0, NVIC_ISPR\nhere: str r1, [r0]\nnext:", 'next'),
        'cpsie': ("    cpsid i\n    WRITE ICSR, 1<<28\nhere: cpsie i\nnext:", 'next'),
        'udf': ("here: udf #0\nnext:", 'here'),
        'udf.w': ("here: .inst.w 0xf7f0a000\nnext:", 'here'),
        'bkpt': ("here: bkpt #0\nnext:", 'here'),
        'unaligned': ("    movs r0, #2\nhere: ldr r1, [r0]\nnext:", 'here'),
        'unmapped load': (f"    LI r0, {UNMAPPED:#x}\nhere: ldr r1, [r0]\nnext:", 'here'),
        'even target': ("    LI r0, next\nhere: bx r0\n    nop\nnext:", 'next'),
    }
    for name, (code, label) in causes.items():
        rig = rig_for(out, "address", f"""
reset:
    movs r1, #1
{code}
    nop
    nop
    EXIT
any:
    ldr r4, [sp, #24]
    EXIT
    .equ svcall, any
    .equ pendsv, any
    .equ systick, any
    .equ nmi, any
    .equ irq0, any
    .equ hardfault, any
""", {'svcall', 'pendsv', 'systick', 'nmi', 'irq0', 'hardfault'})
        reason = rig.run()
        checks.equal((reason, rig.cpu.regs[4]), ('done', rig.sym(label)), f"return-address-{name}",
                     f"stacked PC of {name}: address of '{label}' (here = {rig.sym('here'):#x})")
    # B1.5.3: with bit 0 of a vector clear the handler is entered, and its first instruction takes the HardFault.
    # B1.5.3에 따르면 벡터의 비트 0이 꺼져 있어도 핸들러에 진입하며 첫 명령에서 HardFault가 발생한다.
    rig = rig_for(out, "address_vector", f"""
reset:
    WRITE NVIC_ISER, 1
    WRITE NVIC_ISPR, 1
    b .
    .equ irq0, target - 1           @ the vector table adds 1
target:
    b .
hardfault:{STATE}
    ldr r4, [sp, #24]
    ldr r5, [sp, #28]
    EXIT
""", {'irq0', 'hardfault'})
    checks.equal((rig.run(), rig.log[0], rig.cpu.regs[4], rig.cpu.regs[5] & 0x0100003F),
                 ('done', [0xFFFFFFF1, 3], rig.sym('target'), 16), "even-vector",
                 "even vector of IRQ0: EXC_RETURN and IPSR in the HardFault handler, stacked PC, stacked T and IPSR")


def test_escalated_svc(checks, out):
    """B1.5.4 Priority escalation and the note below ReturnAddress() in B1.5.6: an SVC that escalates to HardFault
    keeps the return address of an SVCall, the instruction after the SVC.  A HardFault handler that just returns
    therefore continues behind the SVC; it must not meet the same SVC again."""
    body = """
reset:
    {before}
here:
    svc #1
next:
    MARK 0xAF7E
    EXIT
hardfault:
    ldr r4, [sp, #24]
    adds r7, #1
    cmp r7, #4                      @ give up: the SVC is executed again and again
    beq 1f
    bx lr
1:  EXIT
"""
    for name, before in (("primask", "cpsid i"), ("same-priority", "WRITE ICSR, 1<<28\n    b .\npendsv:")):
        handlers = {'hardfault', 'pendsv'} if 'pendsv:' in before else {'hardfault'}
        rig = rig_for(out, "svc_escalated", body.replace("{before}", "movs r7, #0\n    " + before), handlers)
        reason = rig.run()
        checks.equal((reason, rig.cpu.regs[4], rig.cpu.regs[7], rig.log[0]), ('done', rig.sym('next'), 1, [0xAF7E]),
                     f"svc-escalated-{name}", f"stacked PC (SVC at {rig.sym('here'):#x}), number of HardFaults, log")


def test_derived_on_entry(checks, out):
    """B1.5.11 and table B1-7: a stacking fault is a HardFault as long as the preempted code has a lower priority than
    HardFault.  That holds for the entry to HardFault itself, too: only STKERR on NMI entry from HardFault locks up."""
    handler = f"""
hardfault:{STATE}
    mrs r0, psp
    OUT r0
    LI r0, NVIC_ISPR
    ldr r0, [r0]
    OUT r0
    EXIT
nmi:{STATE}
    bx lr
"""
    bad = UNMAPPED + 0x100
    frame = bad - 0x20
    for name, trigger, want in (
            ("irq", "WRITE NVIC_ISER, 1\n    WRITE NVIC_ISPR, 1", [0xFFFFFFFD, 3, frame, 1]),
            ("udf", "udf #0", [0xFFFFFFFD, 3, frame, 0]),
            ("push", "push {r0}", [0xFFFFFFFD, 3, frame, 0]),
            ("svc-escalated", "cpsid i\n    svc #0", [0xFFFFFFFD, 3, frame, 0]),
            ("nmi", "WRITE ICSR, 1<<31", [0xFFFFFFFD, 2, 0xFFFFFFFD, 3])):
        source = "reset:" + PSP.format(psp=f"{bad:#x}") + f"    {trigger}\n    b .\n" + handler
        rig = rig_for(out, "derived", source, {'hardfault', 'nmi'})
        reason = rig.run(2000)
        checks.equal((reason, rig.log[0][:4]), ('done', want), f"stacking-fault-{name}",
                     f"{name} with an unusable process stack (EXC_RETURN, IPSR, ...)")

    # The main stack is broken; the HardFault handler first moves MSP to an emergency stack.
    # 메인 스택이 손상돼 HardFault 핸들러가 먼저 MSP를 비상 스택으로 옮긴다.
    rig = rig_for(out, "derived_msp", f"""
reset:
    WRITE NVIC_ISER, 1
    WRITE NVIC_ISPR, 1
    b .
irq0:
    LI r0, {RAM:#x}                 @ the main stack is used up: nothing below
    mov sp, r0
    push {{r0}}
    b .
hardfault:
    LI r0, {STACK_TOP:#x}
    mov sp, r0
{STATE}
    push {{r0-r7}}
    EXIT
""", {'hardfault', 'irq0'})
    checks.equal((rig.run(2000), rig.log[0]), ('done', [0xFFFFFFF1, 3]), "stacking-fault-main-stack",
                 "main stack overflow in an interrupt handler, HardFault handler with an emergency stack")

    # The case an RTOS cares for: a thread runs into the guard region below its stack.
    # RTOS에서 중요한 경우다. 스레드가 자기 스택 아래의 가드 영역을 침범한다.
    rig = rig_for(out, "derived_guard", f"""
    .equ GUARD, 0x20001000          @ 256 bytes, no access; the stack of the thread is above
reset:
    WRITE MPU_TYPE+8, 0
    WRITE MPU_TYPE+12, GUARD
    WRITE MPU_TYPE+16, 0x1000000F
    WRITE MPU_TYPE+4, 5             @ ENABLE and PRIVDEFENA
    dsb
    isb
{PSP.format(psp='0x20001108')}
    push {{r4-r7}}                  @ 16 bytes, but only 8 are left
    b .
hardfault:{STATE}
    LI r0, 0x20002000               @ "kill the thread": give it a new frame
    msr psp, r0
    LI r1, survivor
    str r1, [r0, #24]
    LI r1, 0x01000000
    str r1, [r0, #28]
    bx lr
survivor:
    MARK 0x60
    EXIT
""", {'hardfault'}, mpu=True, unprivileged=True)
    checks.equal((rig.run(2000), rig.log[0]), ('done', [0xFFFFFFFD, 3, 0x60]), "stacking-fault-guard",
                 "PUSH into the MPU guard below the thread stack: the HardFault handler replaces the thread")

    # Table B1-7: STKERR on NMI entry locks up only if the priority before the NMI was that of HardFault.
    # 표 B1-7에 따르면 NMI 진입 중 STKERR가 발생하면 NMI 전 우선순위가 HardFault와 같았을 때만 잠긴다.
    rig = rig_for(out, "derived_nmi", f"""
reset:
    udf #0
hardfault:
    LI r0, {UNMAPPED:#x}
    mov sp, r0
    WRITE ICSR, 1<<31
    b .
nmi:
    b .
""", {'hardfault', 'nmi'})
    reason = rig.run(2000)
    checks.check(reason.startswith('EmuError: lockup'), "stacking-fault-nmi-in-hardfault", f"has to lock up: {reason}")


def test_vector_read(checks, out):
    """Tables B1-6 and B1-7: a bus error on a vector read is a HardFault; only the vectors of reset, NMI and
    HardFault lock the core up."""
    script = """MEMORY { V (rx) : ORIGIN = 0, LENGTH = 0x100  C (rx) : ORIGIN = 0x1000, LENGTH = 0x1000 }
SECTIONS { .vectors : { *(.vectors) } > V  .text : { *(.text) } > C }
"""
    body = f"""
reset:
    WRITE NVIC_ISER, 1
    movs r0, #0
    {{trigger}}
    b .
hardfault:{STATE}
    EXIT
"""
    # The vector table ends early: with 'size' bytes of ROM at 0, the vectors from size / 4 on cannot be read.
    # 벡터 테이블이 일찍 끝난다. 주소 0부터 ROM이 size바이트 있으면 size / 4번 벡터부터 읽을 수 없다.
    lockup = 'EmuError: lockup'
    for name, trigger, size, want in (("irq", "WRITE NVIC_ISPR, 1", 0x40, 'done'), ("systick", "WRITE ICSR, 1<<26", 0x3C, 'done'),
                                      ("pendsv", "WRITE ICSR, 1<<28", 0x38, 'done'), ("svc", "svc #0", 0x2C, 'done'),
                                      ("hardfault", "udf #0", 0x0C, lockup), ("nmi", "WRITE ICSR, 1<<31", 0x08, lockup)):
        path = assemble(out, "vectors", program(body.replace("{trigger}", trigger), {'hardfault'}), script=script)
        machine = Machine()
        machine.map_rom(0, 0x100)
        machine.map_rom(0x1000, 0x1000)
        machine.load_elf(path)
        table = machine.read_bytes(0, size)
        code = machine.read_bytes(0x1000, 0x1000)
        machine, log = Machine(), []
        machine.map_rom(0, table)
        machine.map_rom(0x1000, code)
        machine.map_ram(RAM, 0x10000)
        machine.map_mmio(LOG, 8, None, lambda addr, size, value, core: machine.stop('done') if addr > LOG else log.append(value))
        machine.reset()
        try:
            reason = machine.run(2000)
        except EmuError as error:
            reason = f"EmuError: {error.reason}"
        checks.check(reason.startswith(want) and log == ([0xFFFFFFF9, 3] if want == 'done' else []), f"vector-read-{name}",
                     f"the vector of {name} is outside memory, that of HardFault is {'inside' if size > 0x0C else 'outside, too'}: "
                     f"expected {'the HardFault handler' if want == 'done' else 'a lockup'}, got {reason!r}")


def test_vector_without_mpu(checks, out):
    """B3.5.1 ValidateAddress(): a vector is read with the default memory map, whatever the MPU says about the table."""
    for ctrl in (1, 3):                           # HFNMIENA = 1: the MPU is on when the vector of HardFault is read, too
                                                  # HFNMIENA = 1이면 HardFault 벡터를 읽을 때도 MPU가 켜져 있다.
        rig = rig_for(out, "vector_mpu", f"""
reset:
    b 1f
    .space 0x200                    @ the code is behind the first subregion
1:  WRITE MPU_TYPE+12, 0x00000010   @ region 0: 4 KiB of ROM without subregion 0, which holds the vector table
    WRITE MPU_TYPE+16, 0x06000117
    WRITE MPU_TYPE+12, 0x20000011   @ region 1: RAM
    WRITE MPU_TYPE+16, 0x13000023
    WRITE MPU_TYPE+12, LOG+0x12     @ region 2: the log device
    WRITE MPU_TYPE+16, 0x1300000F
    WRITE MPU_TYPE+4, {ctrl}
    svc #0
    MARK 0x22
    movs r0, #4*11
    ldr r0, [r0]                    @ the same vector as data: refused
    MARK 0xBAD
    EXIT
svcall:
    MARK 0x11
    bx lr
hardfault:
    MARK 0x33
    EXIT
""", {'svcall', 'hardfault'}, mpu=True)
        checks.equal((rig.run(500), rig.log[0]), ('done', [0x11, 0x22, 0x33]), f"vector-without-mpu-{ctrl}",
                     f"MPU_CTRL = {ctrl}, no region covers the vector table: SVCall, thread, HardFault of a data access to the table")


def test_derived_on_return(checks, out):
    """B1.5.8 Integrity checks: a fault while the xPSR is recovered from the process stack is a HardFault, from the
    main stack it is a lockup at HardFault priority."""
    in_handler = "\n    WRITE NVIC_IPR0, 0xC0\n    WRITE NVIC_ISER, 1\n    WRITE NVIC_ISPR, 1\n    b .\nirq0:"
    for name, first, change, value, want in (
            ("psp", PSP.format(psp='0x20001000'), "msr psp, r0", "0xFFFFFFFD", 'done'),
            ("msp", "", "mov sp, r0", "0xFFFFFFF9", 'EmuError: lockup'),
            ("msp-handler", in_handler, "mov sp, r0", "0xFFFFFFF1", 'EmuError: lockup')):
        rig = rig_for(out, "unstack", f"""
reset:{first}
    svc #0
    b .
svcall:
    LI r0, {UNMAPPED:#x}
    {change}
    LI r1, {value}
    bx r1
hardfault:
    EXIT
""", {'svcall', 'hardfault', 'irq0'} if first == in_handler else {'svcall', 'hardfault'})
        reason = rig.run(2000)
        checks.check(reason.startswith(want), f"unstacking-fault-{name}",
                     f"unstacking from an unusable stack ({name}): expected {want!r}, got {reason!r}")


def test_tail_chaining(checks, out):
    """DUI 0497A, 2.3.6 and DDI 0419E, B1.5.12: if an exception is pending that can be taken when a handler returns, the
    core does not pop the frame but goes straight to the next handler.  An RTOS that ends the running thread in a
    handler relies on it: PSP no longer points to a frame, PendSV is pending, and PendSV_Handler loads another thread."""
    body = """
reset:
    LI r0, 0x20001000
    msr psp, r0
    movs r0, #2
    msr control, r0
    isb
    svc #0
    b .
svcall:
    LI r0, {psp}                    @ whatever this is, it is no exception frame
    msr psp, r0
    WRITE ICSR, 1<<28
    bx lr
pendsv:
    mrs r0, psp
    OUT r0
    LI r0, 0x20002000
    msr psp, r0
    LI r1, 0x01000000
    str r1, [r0, #28]
    LI r1, next_thread
    str r1, [r0, #24]
    bx lr
next_thread:
    MARK 0x60
    EXIT
hardfault:
    MARK 0xFA
    EXIT
"""
    for name, psp in (("garbage", 0x20003000), ("unmapped", UNMAPPED)):
        rig = rig_for(out, "tail_chain", body.replace("{psp}", f"{psp:#x}"), {'svcall', 'pendsv', 'hardfault'})
        rig.machine.write_bytes(0x20003000, b"\xA5" * 64)
        checks.equal((rig.run(2000), rig.log[0]), ('done', [psp, 0x60]), f"tail-chain-{name}",
                     f"handler returns with PendSV pending and PSP = {psp:#x} ({name}): PSP in PendSV_Handler, next thread")


def test_kill_thread(checks, out):
    """The whole path of arch/arm/kw_arm_port.c for a stack overflow (kw_arch_fault, KW_FAULT_KILL_THREAD): the push
    into the guard faults, the frame cannot be stored, the HardFault handler moves PSP to a safe place of the dead
    thread's stack - which holds old data, not a frame -, pends PendSV and returns; PendSV starts the next thread."""
    rig = rig_for(out, "kill_thread", f"""
    .equ GUARD, 0x20001000
reset:
    WRITE MPU_TYPE+12, GUARD+0x10
    WRITE MPU_TYPE+16, 0x1000000F
    WRITE MPU_TYPE+4, 5
{PSP.format(psp='0x20001400')}
    LI r0, 0x5A5A5A5A
    mov r1, r0
    mov r2, r0
    mov r3, r0
recurse:
    push {{r0-r3}}
    b recurse
hardfault:{STATE}
    LI r0, 0x20001300
    msr psp, r0
    WRITE ICSR, 1<<28
    bx lr
pendsv:
    LI r0, 0x20002000
    msr psp, r0
    LI r1, 0x01000000
    str r1, [r0, #28]
    LI r1, next_thread
    str r1, [r0, #24]
    bx lr
next_thread:
    MARK 0x60
    EXIT
""", {'hardfault', 'pendsv'}, mpu=True, unprivileged=True)
    checks.equal((rig.run(4000), rig.log[0]), ('done', [0xFFFFFFFD, 3, 0x60]), "kill-thread",
                 "stack overflow into the MPU guard, thread killed, next thread runs")


def test_forced_thread(checks, out):
    """B1.5.8: on a return to thread mode with CONTROL.nPRIV = 1 the IPSR in the frame is discarded, IPSR becomes 0."""
    for name, control, base in (("main-stack", 1, "msp"), ("process-stack", 3, "psp")):
        rig = rig_for(out, "forced_thread", f"""
reset:
    LI r0, 0x20001000
    msr psp, r0
    movs r0, #{control}
    msr control, r0
    isb
    svc #0
    mrs r0, ipsr
    OUT r0
    mrs r0, control
    OUT r0
    LI r0, SYST_CSR
    ldr r0, [r0]                    @ still unprivileged: this access is refused
    EXIT
svcall:
    mrs r0, {base}
    ldr r1, [r0, #28]
    movs r2, #14                    @ pretend that the frame belongs to a PendSV handler
    orrs r1, r2
    str r1, [r0, #28]
    bx lr
hardfault:
    MARK 0xF0
    EXIT
""", {'svcall', 'hardfault'}, unprivileged=True)
        reason = rig.run(2000)
        checks.equal((reason, rig.log[0]), ('done', [0, control, 0xF0]), f"forced-thread-{name}",
                     "return to unprivileged thread mode with IPSR = 14 in the frame (IPSR, CONTROL, access refused)")


def test_frame_rights(checks, out):
    """B1.5.6, B1.5.8: frames are pushed and popped with the rights of the code that was or will be running."""
    body = f"""
reset:
    WRITE MPU_TYPE+12, 0x20001010   @ region 0: 4 KiB at 0x20001000, only for privileged code
    WRITE MPU_TYPE+16, 0x11000017
    WRITE MPU_TYPE+12, 0x00000011   @ region 1: ROM, for everybody
    WRITE MPU_TYPE+16, 0x06000025
    WRITE MPU_TYPE+12, 0x20002012   @ region 2: 8 KiB at 0x20002000, for everybody
    WRITE MPU_TYPE+16, 0x13000019
    WRITE MPU_TYPE+4, 5
    movs r4, #0
    LI r0, {{psp}}
    msr psp, r0
    movs r0, #{{control}}
    msr control, r0
    isb
    svc #0
    b .
svcall:
    MARK 0x11
    LI r0, 0x20001800               @ a frame in the privileged region
    msr psp, r0
    LI r1, 0x01000000
    str r1, [r0, #28]
    LI r1, thread
    str r1, [r0, #24]
    bx lr
thread:
    movs r4, #0x77                  @ in the log of the HardFault handler: the frame was popped, only the next push has failed
    svc #0
hardfault:{STATE}
    OUT r4
    EXIT
"""
    # The privileged thread runs without a fault: 'thread' and 'svcall' call each other until the steps are used up.
    # 특권 스레드는 결함 없이 실행된다. 단계 수를 소진할 때까지 'thread'와 'svcall'이 서로 호출한다.
    for name, psp, control, end, want in (("push", '0x20001800', 3, 'done', [0xFFFFFFFD, 3, 0]),
                                          ("pop", '0x20003000', 3, 'done', [0x11, 0xFFFFFFFD, 3, 0]),
                                          ("privileged", '0x20001800', 2, 'max_steps', [0x11, 0x11])):
        rig = rig_for(out, "frame_rights", body.replace("{psp}", psp).replace("{control}", str(control)), {'svcall', 'hardfault'},
                      mpu=True, unprivileged=True)
        reason = rig.run(500)
        checks.equal((reason, rig.log[0][:len(want)]), (end, want), f"frame-rights-{name}",
                     "process stack in a privileged-only region")


def test_return_from_hardfault(checks, out):
    """B1.5.8, B3.5.4: with HFNMIENA = 0 the MPU is off in the HardFault handler, but not when the frame of the thread is
    popped: a frame in a region without access that only the handler could write is a derived HardFault."""
    rig = rig_for(out, "return_from_hardfault", f"""
reset:
    WRITE MPU_TYPE+12, 0x20001010   @ region 0: no access
    WRITE MPU_TYPE+16, 0x1000000F
    WRITE MPU_TYPE+4, 5
    movs r7, #0
{PSP.format(psp='0x20003000')}
    udf #0
    b .
thread:
    MARK 0x66
    EXIT
hardfault:
    MARK 0x33
    adds r7, #1
    cmp r7, #2
    beq 1f
    LI r0, 0x20001080
    msr psp, r0
    LI r1, 0x01000000
    str r1, [r0, #28]
    LI r1, thread
    str r1, [r0, #24]
    bx lr
1:  EXIT
""", {'hardfault'}, mpu=True, unprivileged=True)
    checks.equal((rig.run(500), rig.log[0]), ('done', [0x33, 0x33]), "return-from-hardfault",
                 "the HardFault handler returns to a frame that only a handler without MPU can read")


def test_special_registers(checks, out):
    """B4.2: which bits MRS and MSR reach, for privileged threads, handlers and unprivileged threads."""
    registers = {'apsr': 'apsr_nzcvq', 'iapsr': 'iapsr_nzcvq', 'eapsr': 'eapsr_nzcvq', 'xpsr': 'xpsr_nzcvq', 'ipsr': 'ipsr',
                 'epsr': 'epsr', 'iepsr': 'iepsr', 'primask': 'primask', 'msp': 'msp', 'psp': 'psp', 'control': 'control'}
    msp, psp = 0x20007F00, 0x20003000
    for context, control, ipsr in (("thread", 0, 0), ("handler", 0, 11), ("unprivileged", 1, 0)):
        for value in (M32, 0, 0x5A5A5A5B, 0x20005552):
            probes = "".join(f"""
    bl restore
    LI r0, {value:#x}
    msr {name}, r0
    isb
    mrs r2, apsr
    mrs r3, iepsr
    mrs r4, primask
    mrs r5, control
    mrs r6, msp
    mrs r7, psp
""" + "".join(f"    OUT r{n}\n" for n in range(2, 8)) for name in registers.values())
            rig = rig_for(out, "special", f"""
reset:
    LI r0, {control}
    msr control, r0
    isb
    {"svc #0" if ipsr else ""}
{"svcall:" if ipsr else ""}
{probes}
    EXIT
restore:                            @ without effect in unprivileged code
    LI r0, {msp:#x}
    msr msp, r0
    LI r0, {psp:#x}
    msr psp, r0
    movs r0, #0
    msr primask, r0
    msr control, r0
    isb
    bx lr
""", {'svcall'} if ipsr else set(), unprivileged=True)
            reason, log = rig.run(20000), rig.log[0]
            for i, name in enumerate(registers):          # CONTROL comes last: afterwards the thread may be unprivileged
                                                          # CONTROL은 마지막에 설정한다. 이후 스레드가 비특권 상태일 수 있다.
                want = {'iepsr': ipsr, 'primask': 0, 'control': control, 'msp': msp, 'psp': psp}
                if context == "unprivileged":
                    want.update(msp=0, psp=0)
                elif name == 'control':
                    want['control'] = value & 1 | (0 if ipsr else value & 2)
                    if value & 1 and not ipsr:
                        want.update(msp=0, psp=0)
                elif name == 'primask':
                    want['primask'] = value & 1
                elif name in ('msp', 'psp'):
                    want[name] = value & ~3
                got = dict(zip(('apsr', *want), log[6 * i:6 * i + 6]))
                if registers[name].endswith('nzcvq'):
                    want['apsr'] = value & 0xF0000000
                else:
                    got.pop('apsr', None)
                checks.equal(got, want, f"special-registers-{context}-{name}-{value:#x}", f"views after MSR {name}, r0 ({reason})")
            if context == "unprivileged":
                checks.equal(rig.cpu.msp, STACK_TOP, f"special-registers-unprivileged-msp-{value:#x}", "MSP is untouched")


def test_scs_bits(checks, out):
    """B3.2-B3.5: write all ones, read back; read-only and reserved bits stay as they are."""
    registers = {0xE000ED00: 0x410CC601, 0xE000ED08: 0xFFFFFF00, 0xE000ED10: 0x16, 0xE000ED14: 0x208, 0xE000ED1C: 0xC0000000,
                 0xE000ED20: 0xC0C00000, 0xE000E014: 0x00FFFFFF, 0xE000E018: 0, 0xE000E01C: 0x80000000, 0xE000E400: 0xC0C0C0C0,
                 0xE000E41C: 0xC0C0C0C0, 0xE000E100: M32, 0xE000E180: 0, 0xE000E200: M32, 0xE000E280: 0, 0xE000ED18: 0,
                 0xE000E104: 0, 0xE000E420: 0, 0xE000ED90: 0x800, 0xE000ED94: 7}
    rig = rig_for(out, "scs", "reset:\n    b .\npoke:\n    str r1, [r0]\n    ldr r0, [r0]\n    bx lr\n", set(), vtor=True, mpu=True,
                  unprivileged=True)
    rig.cpu.primask = 1
    got = {addr: rig.cpu.call(rig.sym('poke'), addr, M32) for addr in registers}
    checks.equal(got, registers, "scs-bits", "registers read back after writing 0xFFFFFFFF")


def test_lockup_causes(checks, out):
    """Table B1-7: every fault, SVC and BKPT at priority -1 or -2 is a lockup."""
    for level, enter in (("hardfault", "udf #0"), ("nmi", "WRITE ICSR, 1<<31")):
        for name, code in (("udf", "udf #1"), ("svc", "svc #0"), ("bkpt", "bkpt #0"),
                           ("load", f"LI r0, {UNMAPPED:#x}\n    ldr r0, [r0]"), ("fetch", f"LI r0, {UNMAPPED + 1:#x}\n    bx r0"),
                           ("even", "LI r0, reset\n    bx r0")):
            rig = rig_for(out, "lockup", f"reset:\n    {enter}\n    b .\n{level}:\n    {code}\n    b .\n", {level})
            reason = rig.run(1000)
            checks.check(reason.startswith('EmuError: lockup'), f"lockup-{level}-{name}", f"{name} in {level}: {reason}")


def test_hfnmiena(checks, out):
    """B3.5.4: with HFNMIENA = 0 the MPU does not apply at a negative priority, not even to what an NMI interrupts."""
    body = """
reset:
    WRITE MPU_TYPE+12, 0x20001010   @ region 0: no access
    WRITE MPU_TYPE+16, 0x1000000F
    WRITE MPU_TYPE+4, {ctrl}
    WRITE NVIC_ISER, 1
    LI r4, 0x20001000
    {trigger}
    MARK 0xE0
    EXIT
nmi:
    ldr r0, [r4]
    push {{lr}}
    MARK 0x22
    pop {{pc}}
irq0:                               @ no negative priority: refused
    push {{lr}}
    WRITE ICSR, 1<<31
    ldr r0, [r4]
    pop {{pc}}
hardfault:
    ldr r0, [r4]
    push {{lr}}
    MARK 0x33
    ldr r0, [sp, #28]
    adds r0, #2
    str r0, [sp, #28]
    pop {{pc}}
"""
    for ctrl, trigger, want in ((5, "WRITE ICSR, 1<<31", ('done', [0x22, 0xE0])), (5, "ldr r0, [r4]", ('done', [0x33, 0xE0])),
                                (5, "WRITE NVIC_ISPR, 1", ('done', [0x22, 0x33, 0xE0])),
                                (7, "WRITE ICSR, 1<<31", ('EmuError: lockup', [])), (7, "ldr r0, [r4]", ('EmuError: lockup', []))):
        rig = rig_for(out, "hfnmiena", body.format(ctrl=ctrl, trigger=trigger), {'nmi', 'hardfault', 'irq0'}, mpu=True,
                      unprivileged=True)
        reason = rig.run(2000)
        checks.equal((reason[:len(want[0])], rig.log[0]), want, f"hfnmiena-{ctrl}-{trigger.split()[1].strip(',')}",
                     f"MPU_CTRL = {ctrl}, {trigger} ({reason})")


def test_host_interface(checks, out):
    """The parts of the API that meet this chapter: 'until' with a handler address, a reset request under step(), and
    cpu.call() of a function that changes CONTROL.SPSEL."""
    rig = rig_for(out, "until", """
reset:
    WRITE NVIC_ISER, 1
idle:
    b idle
irq0:
    adds r4, #1
    bx lr
""", {'irq0'})
    machine, cpu = rig.machine, rig.cpu
    machine.run(200, until=rig.sym('idle'))
    cpu.set_pending(0)
    reason = machine.run(200, until=rig.sym('irq0'))
    checks.equal((reason, cpu.pc, cpu.regs[4]), ('until', rig.sym('irq0'), 0), "until-handler",
                 "run(until=handler) with the interrupt already pending has to stop at the handler (README: 'an address reached "
                 "by core 0'); reason, PC, instructions of the handler already executed")
    rig = rig_for(out, "call_psp", """
reset:
    b .
to_psp:                             @ thread mode continues on the process stack
    msr psp, r0
    movs r0, #2
    msr control, r0
    isb
    bx lr
""", set())
    rig.cpu.call(rig.sym('to_psp'), 0x20001000)
    checks.equal((rig.cpu.msp, rig.cpu.psp, rig.cpu.control), (STACK_TOP, 0x20001000, 2), "call-switches-stack",
                 "MSP, PSP and CONTROL after cpu.call() of a function that sets PSP = 0x20001000 and SPSEL = 1")
    rig = rig_for(out, "step_reset", """
reset:
    LI r0, 0x20001000
    ldr r1, [r0]
    adds r1, #1
    str r1, [r0]
    WRITE AIRCR, 0x05FA0004
    b .
""", set())
    boots = []
    rig.machine.on_sysreset = lambda machine: (boots.append(machine.steps), machine.reset())
    for _ in range(100):
        rig.machine.step()
    checks.check(rig.machine.read32(0x20001000) > 1, "sysreset-step",
                 f"SYSRESETREQ under step(): on_sysreset was called {len(boots)} times, the program has booted "
                 f"{rig.machine.read32(0x20001000)} time(s) in 100 steps, no error is raised")


def run(out, quick):
    checks = Checks("exceptions, case by case with the manual")
    for name, test in list(globals().items()):
        if name.startswith('test_'):
            test(checks, out)
    return [checks]

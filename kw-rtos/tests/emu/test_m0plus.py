"""The Cortex-M0+ options: relocatable vector table, unprivileged execution, MPU."""
import harness
from test_exc import finish, start

FAULT_HANDLER = """
hardfault:                          @ log the stacked PC; resume after the instruction, or - when the PC
    mov r0, sp                      @ is in RAM - at the stacked LR
    mov r1, lr
    lsrs r1, r1, #3
    bcc 1f
    mrs r0, psp
1:  ldr r1, [r0, #24]
    ldr r2, =count
    ldr r3, [r2]
    adds r3, #1
    str r3, [r2]
    lsls r3, r3, #2
    ldr r2, =log - 4
    str r1, [r2, r3]
    lsrs r2, r1, #29
    beq 2f
    ldr r1, [r0, #20]
    lsrs r1, r1, #1
    lsls r1, r1, #1
    subs r1, #2
2:  adds r1, #2
    str r1, [r0, #24]
    bx lr
    .bss
count: .space 4
log: .space 64
"""


def fault_log(machine, elf):
    return [machine.read32(elf.symbol("log") + 4 * i) for i in range(machine.read32(elf.symbol("count")))]


def test_vtor(group, out):
    body = """
reset:
    ldr r0, =0x20000400             @ copy the vector table to RAM
    movs r1, #0
    movs r2, #48
1:  ldr r3, [r1]
    str r3, [r0]
    adds r0, #4
    adds r1, #4
    subs r2, #1
    bne 1b
    ldr r0, =0x20000400
    ldr r1, =other + 1
    str r1, [r0, #4 * 11]           @ another SVCall handler in the copy
first_svc:
    svc #0
    ldr r2, =0xE000ED00
    ldr r1, =0x200004FF
    str r1, [r2, #8]                @ VTOR: bits 7:0 do not exist
    ldr r4, [r2, #8]
    str r0, [r2, #8]
    ldr r5, [r2, #8]
    svc #0
    ldr r6, [r2]                    @ CPUID
    EXIT
svcall:
    PUT '1'
    bx lr
other:
    PUT '2'
    bx lr
"""
    machine, elf, console = start(out, "vtor", body, vtor=True)
    finish(group, "vtor", machine, console, "12")
    cpu = machine.cores[0]
    group.equal((cpu.regs[4], cpu.regs[5]), (0x20000400, 0x20000400), "vtor: VTOR holds bits 31:8 of the table address")
    group.equal(cpu.regs[6], 0x410CC601, "vtor: CPUID is that of a Cortex-M0+")
    machine, elf, console = start(out, "vtor", body)
    finish(group, "no vtor", machine, console, "11")
    group.equal((machine.cores[0].regs[4], machine.cores[0].regs[6]), (0, 0x410CC200),
                "vtor: without the option VTOR reads as zero and the table stays at 0 (Cortex-M0)")

    # reset(vector_table=...) boots from another table, with or without the VTOR option
    # VTOR 옵션 유무와 관계없이 reset(vector_table=...)으로 다른 테이블에서 부팅한다.
    table = 0x8000
    machine.write32(table, 0x20001237)           # bits 1:0 of a stack pointer do not exist
                                                 # 스택 포인터에는 비트 1:0이 없다.
    machine.write32(table + 4, elf.symbol("other") + 1)
    machine.write32(table + 4 * 11, elf.symbol("other") + 1)
    machine.reset(table)
    cpu = machine.cores[0]
    group.equal((cpu.sp, cpu.pc, cpu.xpsr >> 24 & 1), (0x20001234, elf.symbol("other"), 1),
                "reset: MSP and PC come from the given vector table")
    console.data.clear()
    cpu.lr = elf.symbol("first_svc") + 1         # 'other' returns into the program, to its first SVC
                                                 # 'other'가 프로그램의 첫 SVC로 돌아간다.
    finish(group, "reset with a vector table", machine, console, "222")
    group.equal(cpu.regs[4], 0, "reset: without the option VTOR reads as zero even then")

    machine, elf, console = start(out, "vtor_bad", """
reset:
    ldr r2, =0xE000ED08
    ldr r1, =0x30000000             @ nothing is mapped there
    str r1, [r2]
    svc #0
    b .
""", vtor=True)
    error = group.raises(lambda: machine.run(100), "lockup: read of unmapped address 0x3000000c (vector of HardFault)",
                         "vtor: a vector table outside memory: the vector of the SVCall leads to a HardFault, that one to a lockup")
    group.check(error and "0x3000002c (vector of SVCall)" in error.report, "vtor: the report has the first cause, too")


def test_unprivileged(group, out):
    machine, elf, console = start(out, "unpriv", """
reset:
    ldr r0, =0x20001000
    msr psp, r0
    movs r0, #3                     @ nPRIV and SPSEL
    msr control, r0
    isb
    mrs r4, control
    movs r0, #0
    msr control, r0                 @ ignored: unprivileged code cannot give itself privileges
    mrs r5, control
    cpsid i                         @ ignored as well
    ldr r0, =0x20002000
    msr msp, r0                     @ ignored
    mrs r6, msp                     @ reads as zero
    ldr r0, =SYST_CSR
u1: ldr r1, [r0]                    @ the system control space is privileged
u2: str r1, [r0]
    svc #0                          @ the handler takes nPRIV away
    mrs r7, control
    ldr r1, [r0, #12]               @ now it works: SYST_CALIB
    mov r8, r1
    EXIT
svcall:
    mrs r0, control
    mov r9, r0
    mrs r0, primask
    mov r10, r0
    movs r0, #0
    msr control, r0                 @ handler mode: nPRIV is cleared, SPSEL stays as it is
    bx lr
""" + FAULT_HANDLER, unprivileged=True)
    cpu = machine.cores[0]
    finish(group, "unprivileged", machine, console)
    group.equal((cpu.regs[4], cpu.regs[5]), (3, 3), "unprivileged: MSR CONTROL from unprivileged code has no effect")
    group.equal((cpu.regs[6], cpu.regs[10], cpu.msp), (0, 0, 0x20002000),
                "unprivileged: MSR MSP and CPSID are ignored, MRS MSP reads zero")
    group.equal(fault_log(machine, elf), [elf.symbol("u1"), elf.symbol("u2")],
                "unprivileged: reading and writing the system control space faults")
    group.equal((cpu.regs[9], cpu.regs[7]), (1, 2), "unprivileged: CONTROL is 1 in the handler (SPSEL banked), 2 after it")
    group.equal(cpu.regs[8], 0x80000000, "unprivileged: privileged again, the thread can read SYST_CALIB")
    machine, elf, console = start(out, "unpriv_modes", """
reset:
    ldr r5, =SYST_CSR + 12          @ SYST_CALIB: only for privileged code
    bl probe
    mov r8, r0
    movs r0, #1                     @ nPRIV alone: the thread stays on the main stack
    msr control, r0
    isb
    mov r6, sp
    bl probe                        @ the same instruction, already decoded, but unprivileged now
    mov r9, r0
    svc #0
    bl probe                        @ and privileged again
    mov r10, r0
    EXIT
probe:
    movs r0, #0
p1: ldr r0, [r5]
    bx lr
svcall:
    movs r1, #2
    msr control, r1                 @ handler mode: nPRIV is cleared, but SPSEL cannot be set
    mrs r7, control
    bx lr
""" + FAULT_HANDLER, unprivileged=True)
    cpu = machine.cores[0]
    finish(group, "privilege changes", machine, console)
    group.equal(([cpu.regs[i] for i in (8, 9, 10)], fault_log(machine, elf)), ([0x80000000, 0, 0x80000000], [elf.symbol("p1")]),
                "unprivileged: an instruction that ran before is checked again after a change of privilege")
    group.equal((cpu.regs[6], cpu.regs[7]), (0x20002000, 0),
                "unprivileged: nPRIV does not switch the stack; SPSEL cannot be set in handler mode")
    machine, elf, console = start(out, "nopriv", "reset:\n    movs r0, #1\n    msr control, r0\n    mrs r4, control\n    EXIT\n")
    finish(group, "nPRIV without the option", machine, console)
    group.equal(machine.cores[0].regs[4], 0, "unprivileged: without the option nPRIV does not exist")


MPU = """
    .equ MPU_TYPE, 0xE000ED90       @ CTRL +4, RNR +8, RBAR +12, RASR +16
reset:
    ldr r0, =MPU_TYPE
    ldr r4, [r0]
    ldr r1, =regions
    movs r2, #4
1:  ldmia r1!, {r3, r5}
    str r3, [r0, #12]               @ RBAR with VALID selects the region as well
    str r5, [r0, #16]
    subs r2, #1
    bne 1b
    ldr r5, [r0, #8]                @ RNR is 3 now
    movs r1, #1
    str r1, [r0, #8]
    ldr r6, [r0, #12]
    ldr r7, [r0, #16]
    movs r1, #5                     @ ENABLE and PRIVDEFENA
    str r1, [r0, #4]
    dsb
    isb
    PUT 'p'                         @ privileged code may use everything that has no region
    ldr r0, =0x20004000
    str r0, [r0]                    @ and the kernel-only region
    ldr r0, =ramcode + 1
    blx r0                          @ RAM is execute-never, for privileged code too
    ldr r0, =0x20001000
    msr psp, r0
    movs r0, #3
    msr control, r0                 @ now unprivileged, on the process stack
    isb
    ldr r0, =0x20004000
u1: ldr r1, [r0]                    @ kernel-only region
    ldr r0, =0x20008000
    ldr r1, [r0]                    @ read-only region: reading is allowed
    adds r1, #0x5A
u2: str r1, [r0]                    @ writing is not
    str r1, [r0, #0x20]             @ its subregion 1 is disabled: the RAM region underneath applies
    ldr r0, =CONSOLE
u3: str r1, [r0]                    @ no region: nothing for unprivileged code
    ldr r0, =0x20000000
    ldr r1, [r0]                    @ ordinary RAM
    ldr r0, =0x20000800
    str r0, [r0]
    svc #1                          @ the handler switches the MPU off
    ldr r0, =CONSOLE
    movs r1, #'u'
    str r1, [r0]                    @ without MPU the default memory map is open to everybody
    svc #2
    EXIT
svcall:
    mrs r0, psp
    ldr r1, [r0, #24]
    subs r1, #2
    ldrb r1, [r1]
    ldr r0, =MPU_TYPE
    cmp r1, #1
    bne 1f
    PUT 's'
    movs r1, #0
    str r1, [r0, #4]
    bx lr
1:  movs r1, #1                     @ MPU on, but without PRIVDEFENA
    str r1, [r0, #4]
    ldr r2, =CONSOLE
h1: ldr r3, [r2]                    @ now privileged code has no default map either
    ldr r2, =0x20004000
    ldr r3, [r2]                    @ regions still work
    movs r1, #0
    str r1, [r0, #4]                @ the system control space is always accessible
    bx lr
    .balign 4
regions:                            @ RBAR (base, VALID, number), RASR (XN, AP, SRD, size, enable)
    .word 0x00000010, 0x06000023    @ 0: ROM, 256 KiB, read-only, executable
    .word 0x20000011, 0x1300001F    @ 1: RAM, 64 KiB, read-write, execute-never
    .word 0x20004012, 0x11000017    @ 2: 4 KiB, privileged only
    .word 0x20008013, 0x1200020F    @ 3: 256 bytes, read-only for unprivileged code, subregion 1 disabled
    .data
    .balign 4
ramcode:
    bx lr
"""


def test_mpu(group, out):
    machine, elf, console = start(out, "mpu", MPU + FAULT_HANDLER, mpu=True, unprivileged=True)
    cpu = machine.cores[0]
    finish(group, "mpu", machine, console, "psu")
    group.equal([cpu.regs[i] for i in (4, 5, 6, 7)], [0x800, 3, 0x20000001, 0x1300001F],
                "mpu: MPU_TYPE reports 8 regions; RNR, RBAR and RASR read back")
    group.equal(fault_log(machine, elf), [elf.symbol(name) for name in ("ramcode", "u1", "u2", "u3", "h1")],
                "mpu: execute-never, privileged-only, read-only, no region (unprivileged), no region (no PRIVDEFENA)")
    group.equal((machine.read32(0x20008000), machine.read32(0x20008020)), (0, 0x5A),
                "mpu: the read-only region was not written, its disabled subregion was")
    for name, code, why in (("small", "ldr r1, =0x2000000D\n    str r1, [r0, #16]", "a region of 128 bytes"),
                            ("ap", "ldr r1, =0x0400001F\n    str r1, [r0, #16]", "AP = 0b100"),
                            ("ctrl", "movs r1, #2\n    str r1, [r0, #4]", "HFNMIENA without ENABLE"),
                            ("number", "movs r1, #8\n    str r1, [r0, #8]", "region number 8"),
                            ("number16", "movs r1, #16\n    str r1, [r0, #8]", "region number 16")):
        machine, elf, console = start(out, "mpu_" + name, f"reset:\n    ldr r0, =0xE000ED90\n    {code}\n    b .\n", mpu=True)
        group.raises(lambda: machine.run(100), "UNPREDICTABLE: MPU", f"mpu: {why}")


RULES = """
    .equ MPU_TYPE, 0xE000ED90
reset:
    ldr r7, =MPU_TYPE
    ldr r1, =regions
    movs r2, #4
1:  ldmia r1!, {r3, r5}
    str r3, [r7, #12]
    str r5, [r7, #16]
    subs r2, #1
    bne 1b
    movs r1, #5
    str r1, [r7, #4]
    ldr r4, =0x20005001
    blx r4                          @ code in RAM: allowed, although the disabled region 5 would forbid it
    ldr r0, =0x20006101
    blx r0                          @ fetching needs the right to read, not only XN = 0
    ldr r0, =0x20005FFF
    blx r0                          @ the last halfword before the forbidden region: allowed
    ldr r1, =0xF000
    ldr r2, =0x20005FFE
    strh r1, [r2]                   @ now it is the first half of a BL that ends inside the region
    blx r0
    movs r1, #1
    str r1, [r7, #8]                @ RNR
    ldr r1, =0x1300001F
    str r1, [r7, #16]               @ region 1 is execute-never from now on
    blx r4                          @ so this is refused, although it has run before
    movs r1, #2
    str r1, [r7, #8]
    ldr r1, =0x20007003
    str r1, [r7, #12]               @ RBAR without VALID: moves region 2, not region 3
    ldr r6, [r7, #8]
    ldr r0, =0x20006000
    ldr r1, [r0]                    @ open now
    ldr r0, =0x20007000
r1: ldr r1, [r0]                    @ closed
    ldr r5, [r7, #20]               @ no register there (a region alias in ARMv7-M)
    movs r1, #0
    str r1, [r7, #16]               @ region 2 off (a RASR of 0 is no reserved size)
    ldr r1, [r0]
    EXIT
    .balign 4
regions:                            @ RBAR (base, VALID, number), RASR (AP, size, enable)
    .word 0x00000010, 0x06000023    @ 0: ROM, 256 KiB, read-only
    .word 0x20000011, 0x0300001F    @ 1: RAM, 64 KiB, full access, executable
    .word 0x20006012, 0x00000017    @ 2: 4 KiB, no access
    .word 0x20000015, 0x0000001E    @ 5: all of RAM, no access, but not enabled
"""


def test_mpu_rules(group, out):
    machine, elf, console = start(out, "mpu_rules", RULES + FAULT_HANDLER, mpu=True)
    for addr, code in ((0x20005000, 0x4770), (0x20005FFE, 0x4770), (0x20006000, 0xF800), (0x20006100, 0x4770)):
        machine.write16(addr, code)                         # BX lr; at 0x20006000 the second half of a BL
                                                            # BX lr 명령이며 0x20006000에는 BL의 뒷부분이 있다.
    finish(group, "mpu rules", machine, console)
    group.equal(fault_log(machine, elf), [0x20006100, 0x20005FFE, 0x20005000, elf.symbol("r1")],
                "mpu rules: no right to read, a straddling BL, a region that became execute-never, a region that was moved")
    group.equal((machine.cores[0].regs[6], machine.cores[0].regs[5]), (2, 0),
                "mpu rules: RBAR without VALID leaves the region number alone; the word after RASR reads as zero")


RIGHTS = {0: ("", ""), 1: ("rw", ""), 2: ("rw", "r"), 3: ("rw", "rw"), 5: ("r", ""), 6: ("r", "r"), 7: ("r", "r")}


def test_mpu_rights(group, out):
    """Every access permission code, for privileged and for unprivileged code: read, write, execute."""
    machine, elf, console = start(out, "mpu_rights", """
reset:
    b .
poke:
    str r1, [r0]
    bx lr
peek:
    ldr r0, [r0]
    bx lr
jump:
    bx r0                           @ the code there is BX lr
load:
    ldmia r0!, {r2, r3}
    bx lr
store:
    movs r2, #0
    stmia r0!, {r1, r2}
    bx lr
hardfault:
    movs r7, #1                     @ refused: go on at the stacked LR
    ldr r0, [sp, #20]
    subs r0, #1
    str r0, [sp, #24]
    bx lr
""", mpu=True, unprivileged=True)
    cpu, region = machine.cores[0], 0x20004000
    machine.write16(region, 0x4770)
    for addr, value in ((0xE000ED9C, 0x00000010), (0xE000EDA0, 0x06000023),     # region 0: ROM, for everybody
        # 영역 0은 모두가 쓰는 ROM이다.
                        (0xE000ED9C, 0x20000011), (0xE000EDA0, 0x0300001F),     # region 1: RAM, for everybody
                            # 영역 1은 모두가 쓰는 RAM이다.
                        (0xE000ED9C, region | 0x12), (0xE000ED94, 1)):          # region 2, 256 bytes; no default map
                            # 영역 2는 256바이트이며 기본 맵이 없다.
        cpu.call(elf.symbol("poke"), addr, value)
    for ap, rights in RIGHTS.items():
        for xn in (0, 1):
            cpu.call(elf.symbol("poke"), 0xE000EDA0, xn << 28 | ap << 24 | 0x0F)
            for level, allowed in enumerate(rights):
                got = ""
                for letter, function in (("r", "peek"), ("r", "load"), ("w", "poke"), ("w", "store"), ("x", "jump")):
                    cpu.control, cpu.regs[7] = level, 0
                    cpu.call(elf.symbol(function), region + (letter == "x"), 0x4770)
                    got += letter * (1 - cpu.regs[7])
                cpu.control = 0
                group.equal(got, "".join(2 * letter for letter in allowed) + "x" * ("r" in allowed and not xn),
                            f"mpu rights: AP = {ap:03b}, XN = {xn}, {'un' * level}privileged code: LDR, LDM, STR, STM, fetch")


GUARD = """
    .equ MPU_TYPE, 0xE000ED90
    .equ GUARD, 0x20001000          @ 256 bytes without access below the process stack
reset:
    ldr r0, =MPU_TYPE
    ldr r1, =regions
    movs r2, #3
1:  ldmia r1!, {r3, r5}
    str r3, [r0, #12]
    str r5, [r0, #16]
    subs r2, #1
    bne 1b
    ldr r1, =ctrl
    ldr r1, [r1]
    str r1, [r0, #4]
    dsb
    isb
    ldr r4, [r0, #4]
    ldr r1, =0x40010001             @ a region without XN overrides the default memory map ...
    blx r1
    PUT 'x'
    ldr r1, =0xE0200001             @ ... but not in the system region
    blx r1
    PUT 'y'
    ldr r0, =GUARD + 0x110          @ room for half a frame
    msr psp, r0
    movs r0, #2
    msr control, r0
    isb
    svc #0                          @ the frame would reach into the guard
after:
    PUT 'z'
    EXIT
svcall:
    PUT 's'
    bx lr
hardfault:
    PUT 'H'
    ldr r1, =GUARD
    ldr r5, [r1]                    @ HFNMIENA = 0: the MPU is off in this handler; = 1: this is a lockup
    mov r6, lr
    lsrs r0, r6, #3                 @ which stack?
    bcs 2f
    ldr r2, [sp, #20]               @ main stack: the refused call; go on at the stacked LR
    subs r2, #1
    str r2, [sp, #24]
    bx lr
2:  mrs r0, psp                     @ process stack: it is broken; give it a new frame that continues at 'after'
    mov r7, r0
    ldr r0, =GUARD + 0x200
    msr psp, r0
    ldr r2, =after
    str r2, [r0, #24]
    ldr r2, =0x01000000
    str r2, [r0, #28]
    ldr r3, =0xE000ED24             @ and drop the SVCall that could not be taken (SHCSR)
    movs r2, #0
    str r2, [r3]
    bx lr
    .balign 4
regions:                            @ RBAR (base, VALID, number), RASR (AP, size, enable); all 256 bytes
    .word GUARD | 0x10, 0x0000000F
    .word 0x40010011, 0x0300000F
    .word 0xE0200012, 0x0300000F
    .data
ctrl: .word 0
"""


def test_mpu_guard(group, out):
    """A stack that runs into a no-access region, regions and execute-never, and HFNMIENA."""
    for ctrl in (5, 7):                                     # ENABLE and PRIVDEFENA, then HFNMIENA as well
                                                            # 먼저 ENABLE과 PRIVDEFENA를 설정하고 이후 HFNMIENA도 설정한다.
        machine, elf, console = start(out, "mpu_guard", GUARD, mpu=True)
        cpu = machine.cores[0]
        for base in (0x40010000, 0xE0200000):
            machine.map_ram(base, 0x100)
            machine.write16(base, 0x4770)                   # BX lr
                                                            # BX lr 명령
        machine.write32(elf.symbol("ctrl"), ctrl)
        if ctrl == 5:
            finish(group, "mpu guard", machine, console, "xHyHz")
            group.equal((cpu.regs[4], cpu.regs[6]), (5, 0xFFFFFFFD),
                        "mpu guard: MPU_CTRL reads back; the HardFault handler gets the EXC_RETURN of the thread")
            group.equal(cpu.regs[7], 0x20001110 - 0x20, "mpu guard: PSP has moved down by the frame")
            group.check("stacking for SVCall" in cpu.fault_reason, f"mpu guard: fault_reason: {cpu.fault_reason}")
            group.equal(machine.read_bytes(0x20001000, 0x100), bytes(0x100), "mpu guard: nothing was written to the guard")
        else:
            group.raises(lambda: machine.run(1000), "lockup: read at 0x20001000", "mpu guard: HFNMIENA = 1")


def run(out, quick):
    return harness.run_tests("Cortex-M0+ options", out, test_vtor, test_unprivileged, test_mpu, test_mpu_rules, test_mpu_rights,
                             test_mpu_guard)

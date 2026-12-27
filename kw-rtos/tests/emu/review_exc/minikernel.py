"""A complete preemptive round-robin kernel for ARMv6-M, run for hundreds of context switches.

Three threads on process stacks: two 'hogs' keep a pattern in r0-r12 and LR and compare all of them all the time,
the 'sleeper' blocks in SVC for 1 to 5 ticks.  SysTick counts ticks, wakes the sleeper and pends PendSV; PendSV
saves r4-r11 through the low registers and picks the next ready thread.  The hogs also update a 64-bit counter
in a critical section (CPSID, or a supervisor call when the threads are unprivileged).  Supervisor calls: 0 start,
1 sleep, 2 add.

The program checks itself.  Independently of that the host follows the trace: whenever a thread goes on, all of
its registers must be what they were when it was interrupted, and the switches must follow the round-robin rule.
"""
from .support import Checks, Rig, assemble, program

STACK = 512                                       # bytes per thread, naturally aligned: one MPU region
                                                  # 스레드당 바이트 수다. 크기에 맞게 정렬한 MPU 영역 하나다.


def hog(name, index, seed, step, privileged):
    """Fill r1-r12 and LR with the pattern in r0, compare them four times, count, change the pattern."""
    others = [f"r{n}" for n in range(1, 13)] + ['lr']
    fill = "\n".join(f"    mov {reg}, r0" for reg in others)
    compare = "\n".join(f"    cmp {reg}, r0\n    bne 9f" for reg in others)
    if privileged:
        add = f"""
    LI r3, shared
    movs r4, #0
    cpsid i                         @ 64-bit addition, one word after the other
    ldr r1, [r3]
    ldr r2, [r3, #4]
    adds r1, #{step}
    adcs r2, r4
    str r1, [r3]
    ldr r5, [r3, #{8 + 4 * index}]
    adds r5, #1
    str r2, [r3, #4]
    str r5, [r3, #{8 + 4 * index}]
    cpsie i"""
    else:
        add = f"""
    mov r7, r0
    movs r0, #{step}
    movs r1, #{4 * index}
    svc #2
    mov r0, r7"""
    return f"""
{name}:
    LI r0, {seed:#x}
1:
{fill}
    .rept 4
{compare}
    b 2f
9:  b bad
2:
    .endr
{add}
    LI r1, 0x01000193
    muls r0, r1
    adds r0, #{step}
    b 1b
"""


def source(period, shpr2, shpr3, switches, control, mpu, stack_top):
    set_region = """
    .if {mpu}                       @ region 2: the stack of the thread in r3 (index in r2)
    LI r0, MPU_TYPE+12
    LI r1, stacks+0x12
    lsls r2, r2, #9
    adds r1, r1, r2
    str r1, [r0]
    LI r1, 0x13000011
    str r1, [r0, #4]
    dsb
    isb
    .endif
""".replace("{mpu}", str(int(mpu)))
    return program(f"""
    .equ PENDSVSET, 1 << 28
reset:
    ldr r4, =tcbs                   @ a hand-made context for every thread: r4-r11, then the hardware frame
    ldr r5, =stacks+{STACK - 64}
    ldr r6, =entries
    movs r7, #3
1:  str r5, [r4]
    ldr r1, [r6]
    str r1, [r5, #56]
    ldr r1, =0x01000000
    str r1, [r5, #60]
    adds r4, #8
    ldr r1, ={STACK}
    adds r5, r5, r1
    adds r6, #4
    subs r7, #1
    bne 1b
    WRITE SHPR2, {shpr2:#x}
    WRITE SHPR3, {shpr3:#x}
    .if {int(mpu)}                  @ 0: ROM for everybody, 1: 256 bytes of shared data, 3: the log device
    WRITE MPU_TYPE+12, 0x00000010
    WRITE MPU_TYPE+16, 0x06000025
    WRITE MPU_TYPE+12, data+0x11
    WRITE MPU_TYPE+16, 0x1300000F
    WRITE MPU_TYPE+12, 0x40000013
    WRITE MPU_TYPE+16, 0x1300000F
    WRITE MPU_TYPE+4, 5
    .endif
    svc #0
    b bad
    .ltorg

svcall:
    mov r0, lr
    lsrs r0, r0, #3                 @ C = EXC_RETURN bit 2: the caller runs on the process stack
    mrs r0, psp
    bcs 1f
    mov r0, sp
1:  ldr r1, [r0, #24]
    subs r1, #2
    ldrb r1, [r1]                   @ number of the call
    cmp r1, #1
    blo svc_start
    beq svc_sleep
    cmp r1, #2
    beq 2f
    b bad
2:  ldr r1, [r0]                    @ add r0 to the shared counter, count the call at offset r1
    ldr r2, [r0, #4]
    ldr r3, =shared
    adds r2, r2, r3
    ldr r0, [r2, #8]
    adds r0, #1
    str r0, [r2, #8]
    ldr r0, [r3]
    ldr r2, [r3, #4]
    adds r0, r0, r1
    movs r1, #0
    adcs r2, r1
    str r0, [r3]
    str r2, [r3, #4]
    bx lr
svc_sleep:                          @ block the caller for r0 ticks; result: the tick of its wake-up
    ldr r1, [r0]
    ldr r2, =tick
    ldr r2, [r2]
    adds r1, r1, r2
    str r1, [r0]
    ldr r2, =current
    ldr r2, [r2]
    str r1, [r2, #4]
    ldr r1, =ICSR
    ldr r2, =PENDSVSET
    str r2, [r1]
    bx lr
svc_start:                          @ never returns to its caller: the first thread starts
    ldr r3, =tcbs
    ldr r2, =current
    str r3, [r2]
    movs r2, #0
{set_region}
    WRITE SYST_RVR, {period - 1}
    WRITE SYST_CVR, 0
    WRITE SYST_CSR, 7
    movs r0, #{control & 1}
    msr control, r0                 @ nPRIV; SPSEL follows from EXC_RETURN
    isb
    LI r0, {stack_top:#x}
    mov sp, r0                      @ the main stack is empty again
    ldr r3, =tcbs
    movs r0, #2                     @ 0xFFFFFFFD
    mvns r0, r0
    mov lr, r0
    b restore
    .ltorg

systick:
    push {{r4, lr}}
    ldr r0, =tick
    ldr r1, [r0]
    adds r1, #1
    str r1, [r0]
    ldr r2, =tcbs
    movs r3, #3
1:  ldr r4, [r2, #4]
    cmp r4, r1
    bne 2f
    movs r4, #0                     @ its time has come
    str r4, [r2, #4]
2:  adds r2, #8
    subs r3, #1
    bne 1b
    ldr r0, =ICSR
    ldr r1, =PENDSVSET
    str r1, [r0]
    pop {{r4, pc}}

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
    str r0, [r1]
    mov r3, r1                      @ round robin: the next thread that is not asleep
    ldr r4, =tcbs+24
1:  adds r3, #8
    cmp r3, r4
    bne 2f
    ldr r3, =tcbs
2:  ldr r0, [r3, #4]
    cmp r0, #0
    bne 1b
    str r3, [r2]
    cmp r1, r3
    beq 3f
    ldr r0, =tick                   @ log: tick << 8 | old thread << 4 | new thread
    ldr r0, [r0]
    lsls r0, r0, #8
    ldr r4, =tcbs
    subs r1, r1, r4
    subs r2, r3, r4
    lsls r1, r1, #1
    lsrs r2, r2, #3
    orrs r0, r1
    orrs r0, r2
    LI r1, LOG
    str r0, [r1]
    ldr r1, =switches
    ldr r0, [r1]
    adds r0, #1
    str r0, [r1]
    ldr r4, ={switches}
    cmp r0, r4
    bne 4f
    LI r1, LOG+4
    str r0, [r1]
4:
{set_region}
3:
restore:                            @ r3 = the thread to run
    ldr r0, [r3]
    adds r0, #16
    ldmia r0!, {{r4-r7}}
    mov r8, r4
    mov r9, r5
    mov r10, r6
    mov r11, r7
    msr psp, r0
    subs r0, #32
    ldmia r0!, {{r4-r7}}
    bx lr
    .ltorg
hardfault:
bad:                                @ a thread or a handler has found something wrong
    LI r0, 0xBAD
    LI r1, LOG
    str r0, [r1]
    EXIT
{hog('hog_a', 0, 0x1234567, 3, not control & 1)}
{hog('hog_b', 1, 0x89ABCDE, 5, not control & 1)}
sleeper:                            @ r4 = number of the turn, copied to r5-r11 so that every switch shows
    movs r4, #0
1:  mov r5, r4
    mov r6, r4
    mov r7, r4
    mov r8, r4
    mov r9, r4
    mov r10, r4
    mov r11, r4
    lsls r0, r4, #30
    lsrs r0, r0, #30
    adds r0, #1
    cmp r4, #7
    bne 2f
    movs r0, #5
2:  svc #1                          @ sleep for r0 ticks
    ldr r1, =tick
    ldr r1, [r1]
    subs r1, r1, r0                 @ not too early (this wraps), and at most two ticks late: two other threads
    cmp r1, #2
    bhi 3f
    .irp reg, r5, r6, r7, r8, r9, r10, r11
    cmp \\reg, r4
    bne 3f
    .endr
    b 4f
3:  b bad
4:  ldr r1, =shared
    adds r4, #1
    str r4, [r1, #16]
    b 1b
    .ltorg
    .balign 4
entries: .word hog_a, hog_b, sleeper
    .bss
    .balign {STACK}
stacks: .space 3 * {STACK}
tcbs: .space 24                     @ per thread: stack pointer, tick of the wake-up or 0
current: .space 4
switches: .space 4
    .balign 256
data:
shared: .space 8                    @ then the turns of hog A, hog B and the sleeper
turns: .space 12
tick: .space 4
    .balign 256
""", {'svcall', 'pendsv', 'systick', 'hardfault'}, stack=stack_top)


class Watch:
    """Follows the trace of one core and compares the registers of a thread before and after every interruption."""

    def __init__(self, machine, cpu, elf):
        self.machine, self.cpu, self.current, self.tcbs = machine, cpu, elf.symbol('current'), elf.symbol('tcbs')
        self.in_thread, self.saved, self.owner, self.wrong, self.resumed = False, {}, None, [], 0
        self.top = cpu.msp

    def __call__(self, pc):
        cpu, read = self.cpu, self.machine.read32
        if cpu.ipsr:
            if self.in_thread:                    # first instruction of the handler: rebuild the thread's registers
                                                  # 핸들러의 첫 명령에서 스레드 레지스터를 복원한다.
                frame = cpu.psp
                word = [read(frame + 4 * i) for i in range(8)]
                sp = frame + 0x20 + (word[7] >> 7 & 4)
                self.saved[self.owner] = word[:4] + cpu.regs[4:12] + [word[4], sp, word[5], word[6], word[7] & ~0x200]
            self.in_thread = False
            return
        if cpu.control & 2 and not self.in_thread:
            self.in_thread, self.owner = True, read(self.current)
            before = self.saved.get(self.owner)
            if before is not None:
                self.resumed += 1
                now = cpu.regs[:15] + [pc, cpu.xpsr]
                first = 1 if self.machine.read16(pc - 2) == 0xDF01 else 0     # SVC #1 returns a value in r0
                    # SVC #1은 r0에 값을 반환한다.
                if now[first:] != before[first:] or cpu.msp != self.top:
                    self.wrong.append((hex(pc), [hex(v) for v in now], [hex(v) for v in before], hex(cpu.msp)))


def check_schedule(log):
    """The switches (tick, old, new) must be a round robin in which only the sleeper (2) is ever skipped."""
    wrong = []
    for word, following in zip(log, log[1:]):
        new, old = word & 15, following >> 4 & 15
        if new != old:
            wrong.append(f"{following:#x} does not continue {word:#x}")
    for word in log:
        old, new = word >> 4 & 15, word & 15
        if new not in ((old + 1) % 3, 0 if old == 1 else -1):
            wrong.append(f"{word:#x} skips a ready thread")
    return wrong


def run(out, quick):
    checks, switches = Checks("a preemptive kernel"), 300 if quick else 1800
    variants = {                                  # period, SHPR2, SHPR3, CONTROL, machine options
                                                  # 주기, SHPR2, SHPR3, CONTROL, 머신 옵션
        'lockstep': (211, 0, 0xC0C00000, 2, {}),
        'tick-above-pendsv': (173, 0x80000000, 0x40C00000, 2, {}),
        'cycles': (307, 0, 0xC0C00000, 2, {'schedule': 'cycles'}),
        'unprivileged': (223, 0, 0xC0C00000, 3, {'vtor': True, 'unprivileged': True}),
        'mpu': (251, 0, 0xC0C00000, 3, {'vtor': True, 'unprivileged': True, 'mpu': True}),
        'mpu-cycles': (389, 0x40000000, 0x80C00000, 3, {'unprivileged': True, 'mpu': True, 'schedule': 'cycles'}),
        '2-cores': (199, 0, 0xC0C00000, 2, {}),
        '2-cores-random': (241, 0, 0xC0C00000, 2, {'schedule': 'random', 'seed': 5}),
    }
    total = resumed = 0
    for name, (period, shpr2, shpr3, control, options) in variants.items():
        cores = 2 if name.startswith('2') else 1
        paths = []
        for i in range(cores):
            text = source(period + 14 * i, shpr2, shpr3, switches, control, options.get('mpu', False), 0x20008000 + 0x10000 * i)
            paths.append(assemble(out, f"minikernel_{i}", text, rom=0x10000 * i, ram=0x20000000 + 0x10000 * i))
        for watched in (True, False):             # with the trace hook, and at full speed
                                                  # 추적 훅을 켠 경우와 최고 속도로 실행하는 경우
            rig = Rig(*paths, ncores=cores, bases=[0x10000 * i for i in range(cores)], **options)
            watches = [Watch(rig.machine, cpu, elf) for cpu, elf in zip(rig.machine.cores, rig.elfs)]
            if watched:
                rig.machine.trace = lambda core, pc, text: watches[core](pc)
            reason = rig.run(5_000_000)
            for i, elf in enumerate(rig.elfs):
                ident = f"minikernel-{name}{f'-core{i}' if cores > 1 else ''}{'' if watched else '-fast'}"
                word = lambda symbol, index=0: rig.machine.read32(elf.symbol(symbol) + 4 * index)  # noqa: E731, B023
                log, turns = rig.log[i], [word('turns', n) for n in range(3)]
                checks.check(reason == 'done' and word('switches') == switches == len(log) and 0xBAD not in log, ident,
                             f"{reason}, {word('switches')} switches, log ends with {[hex(v) for v in log[-3:]]}")
                checks.equal(word('shared') | word('shared', 1) << 32, 3 * turns[0] + 5 * turns[1], ident + "-counter",
                             "64-bit counter updated in critical sections")
                checks.check(min(turns) > switches // 25, ident + "-progress", f"turns of the threads: {turns}")
                checks.check(not check_schedule(log), ident + "-order", f"round robin: {check_schedule(log)[:3]}")
                if watched:
                    # Fewer resumptions than switches: a tick during PendSV switches again before the thread runs.
                    # PendSV 도중 틱이 오면 스레드가 실행되기 전에 다시 전환하므로 재개 횟수가 전환 횟수보다 적다.
                    checks.check(not watches[i].wrong and watches[i].resumed > switches // 2, ident + "-registers",
                                 f"registers after an interruption: {watches[i].wrong[:1]}, {watches[i].resumed} resumptions")
                    resumed += watches[i].resumed
                total += word('switches')
    checks.note(f"{len(variants)} variants, {total} context switches, {resumed} resumptions compared register by register")
    return [checks]

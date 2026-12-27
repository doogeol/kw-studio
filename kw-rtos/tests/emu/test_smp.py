"""Multi-core tests: lockstep interleaving, per-core devices and system control space, schedules.

All cores run the same binary.  A core finds out who it is from the COREID register of the Smp device and
gives itself a stack of its own.
"""
import harness
from kwemu import devices
from test_exc import finish, program

SMP_BASE, IPI_IRQ, LOOPS = 0x40001000, 2, 1000
ENTRY = """
    .equ SMP, 0x40001000
reset:
    ldr r0, =SMP
    ldr r7, [r0]                    @ r7 = number of this core
    ldr r6, [r0, #4]                @ r6 = number of cores
    lsls r1, r7, #10
    ldr r2, =STACK_TOP
    subs r2, r2, r1
    mov sp, r2                      @ 1 KiB of stack for every core
"""


def start(out, name, body, ncores, **options):
    machine, elf, console = harness.machine_for(harness.assemble(out, "smp_" + name, program(ENTRY + body)),
                                                ncores, **options)
    devices.Smp(SMP_BASE, IPI_IRQ).attach(machine)
    return machine, elf, console


RACE = f"""
    ldr r0, =counter
    ldr r5, ={LOOPS}
    ldr r4, =mode
    ldr r4, [r4]
    cmp r4, #1
    beq masked
    bhi locked
plain:                              @ mode 0: load, add, store with nothing to protect them
    ldr r1, [r0]
    adds r1, #1
    str r1, [r0]
    subs r5, #1
    bne plain
    b done
masked:                             @ mode 1: the same with this core's interrupts masked
    cpsid i
    ldr r1, [r0]
    adds r1, #1
    str r1, [r0]
    cpsie i
    subs r5, #1
    bne masked
    b done
locked:                             @ mode 2: Peterson's algorithm for cores 0 and 1
    ldr r2, =flags                  @ flag[0], flag[1], turn
    lsls r3, r7, #2                 @ offset of my flag
    movs r4, #4
    subs r4, r4, r3                 @ offset of the other flag
    movs r6, #1
    subs r6, r6, r7                 @ number of the other core
1:  movs r1, #1
    str r1, [r2, r3]                @ flag[me] = 1
    str r6, [r2, #8]                @ turn = other
2:  ldr r1, [r2, r4]                @ wait while flag[other] && turn == other
    cmp r1, #0
    beq 3f
    ldr r1, [r2, #8]
    cmp r1, r6
    beq 2b
3:  ldr r1, [r0]                    @ critical section
    adds r1, #1
    str r1, [r0]
    movs r1, #0
    str r1, [r2, r3]                @ flag[me] = 0
    subs r5, #1
    bne 1b
done:
    wfi                             @ nothing will wake this core: the run ends when all cores are here
    b done
    .data
mode: .word 0
    .bss
counter: .space 4
flags: .space 12
"""


def race(out, ncores, mode, schedule='lockstep', seed=1, trace=None, steps=400000):
    machine, elf, _ = start(out, "race", RACE, ncores, schedule=schedule, seed=seed)
    machine.write32(elf.symbol("mode"), mode)
    machine.trace = trace
    reason = machine.run(steps)
    return reason, machine.read32(elf.symbol("counter")), machine


def test_race(group, out):
    for ncores in (2, 4):
        for mode, name in ((0, "unprotected"), (1, "protected by CPSID only")):
            reason, counter, machine = race(out, ncores, mode)
            group.equal(reason, 'idle', f"race, {ncores} cores, {name}: all cores finish and sleep")
            # In lockstep every core loads the counter in the same step, adds in the next and stores in the
            # third: all cores store the same value, so each round counts once instead of ncores times.
            # 모든 코어가 보조를 맞춰 같은 단계에 카운터를 읽고 다음 단계에 더하며 세 번째에 저장한다. 같은 값을 저장하므로 매번
            # ncores번 대신 한 번만 증가한다.
            group.equal(counter, LOOPS, f"race, {ncores} cores, {name}: updates are lost, {LOOPS} of "
                        f"{ncores * LOOPS} increments survive")
            group.check(all(cpu.cycles == machine.steps for cpu in machine.cores),
                        f"race, {ncores} cores, {name}: every core's clock equals the number of machine steps")
    for schedule, seed in (('lockstep', 1), ('cycles', 1), ('random', 1), ('random', 2), ('random', 3)):
        reason, counter, _ = race(out, 2, 2, schedule, seed, steps=2_000_000)
        group.equal((reason, counter), ('idle', 2 * LOOPS),
                    f"race, Peterson lock, {schedule} schedule (seed {seed}): no update is lost")
    counts = [race(out, 2, 0, 'random', seed)[1] for seed in (1, 2, 3)]
    group.check(all(LOOPS <= count < 2 * LOOPS for count in counts) and len(set(counts)) > 1,
                f"race, random schedule: unprotected updates are lost, differently for each seed ({counts})")


def test_determinism(group, out):
    def trace_of(schedule, seed):
        events = []
        race(out, 2, 0, schedule, seed, trace=lambda core, pc, text: events.append((core, pc)), steps=3000)
        return events

    first = trace_of('lockstep', 1)
    group.check(len(first) == 6000 and first == trace_of('lockstep', 1), "determinism: two lockstep runs give the same trace")
    group.check(all(core == i % 2 for i, (core, pc) in enumerate(first)),
                "determinism: lockstep alternates the cores instruction by instruction, core 0 first")
    group.check(all(a[1] == b[1] for a, b in zip(first[0::2], first[1::2])),
                "determinism: in lockstep both cores are always at the same instruction of the race")
    seed7 = trace_of('random', 7)
    group.check(seed7 == trace_of('random', 7), "determinism: the random schedule repeats for the same seed")
    group.check(seed7 != trace_of('random', 8), "determinism: another seed gives another interleaving")
    group.check(len(seed7) == 3000 and any(a[0] == b[0] for a, b in zip(seed7, seed7[1:])),
                "determinism: the random schedule runs one core per step, sometimes the same one twice")
    shares = [sum(core for core, pc in trace_of('random', seed)) / 3000 for seed in (0, 7, 8, 9)]
    group.check(all(0.45 < share < 0.55 for share in shares), f"determinism: the random schedule is fair, seed 0 included ({shares})")


def test_visibility(group, out):
    """Lockstep order: a core sees what a lower numbered core writes in the same step, not what a higher one does."""
    machine, elf, _ = start(out, "visibility", """
    ldr r0, =shared
    movs r1, #1
    cmp r7, #0
    bne other                       @ taken or not, a branch is one step: the cores stay side by side
    str r1, [r0]                    @ step n      core 0 writes A
    ldr r4, [r0, #4]                @ step n + 1  core 0 reads B ...
    ldr r5, [r0, #4]                @ step n + 2  ... and reads it again
1:  wfi
    b 1b
other:
    ldr r4, [r0]                    @ step n      core 1 reads A
    str r1, [r0, #4]                @ step n + 1  core 1 writes B
2:  wfi
    b 2b
    .bss
shared: .space 8                    @ A, B
""", 2)
    group.equal(machine.run(100), 'idle', "visibility: both cores come to their end")
    first, second = machine.cores
    group.equal((second.regs[4], first.regs[4], first.regs[5]), (1, 0, 1), "visibility: core 1 reads A in the step in which "
                "core 0 writes it; core 0 reads the old B in the step in which core 1 writes it, and the new one a step later")


def test_ipi(group, out):
    for ncores in (2, 4):
        machine, elf, console = start(out, "ipi", f"""
    ldr r0, =CONSOLE
    movs r1, #'0'
    adds r1, r1, r7
    str r1, [r0]                    @ every core prints its digit
    ldr r0, =ids
    lsls r2, r7, #2
    ldr r1, =0x100
    adds r1, r1, r7
    str r1, [r0, r2]                @ ids[core] = 0x100 + core
    cmp r7, #0
    beq boss
    ldr r0, =NVIC_ISER              @ workers: enable the IPI interrupt and sleep
    movs r1, #1 << {IPI_IRQ}
    str r1, [r0]
    ldr r0, =ready
    str r1, [r0, r2]
1:  wfi
    b 1b
boss:
    ldr r0, =ready                  @ core 0: wait until every worker is ready
    movs r1, #1
2:  lsls r2, r1, #2
3:  ldr r3, [r0, r2]
    cmp r3, #0
    beq 3b
    adds r1, #1
    cmp r1, r6
    blo 2b
    movs r1, #1
    lsls r1, r6
    subs r1, #2                     @ all cores but this one
    ldr r5, =SMP
    str r1, [r5, #8]
    ldr r0, =counts
    movs r1, #1
4:  lsls r2, r1, #2
5:  ldr r3, [r0, r2]                @ wait until every worker has seen its interrupt
    cmp r3, #1
    bne 5b
    adds r1, #1
    cmp r1, r6
    blo 4b
    movs r1, #2                     @ then core 1 alone, twice
    str r1, [r5, #8]
6:  ldr r3, [r0, #4]
    cmp r3, #2
    bne 6b
    str r1, [r5, #8]
7:  ldr r3, [r0, #4]
    cmp r3, #3
    bne 7b
    movs r0, #0
    EXIT
irq{IPI_IRQ}:
    ldr r0, =SMP
    ldr r1, [r0]
    lsls r1, r1, #2
    ldr r0, =counts
    ldr r2, [r0, r1]
    adds r2, #1
    str r2, [r0, r1]                @ counts[core]++
    bx lr
    .bss
ids: .space 16
ready: .space 16
counts: .space 16
""", ncores)
        finish(group, f"ipi, {ncores} cores", machine, console)
        words = lambda name: [machine.read32(elf.symbol(name) + 4 * i) for i in range(ncores)]  # noqa: E731
        group.equal(words("ids"), [0x100 + i for i in range(ncores)], f"ipi, {ncores} cores: COREID is different for every core")
        group.equal([cpu.regs[6] for cpu in machine.cores], [ncores] * ncores, f"ipi, {ncores} cores: NCORES")
        group.equal(words("counts"), [0, 3] + [1] * (ncores - 2), f"ipi, {ncores} cores: only the addressed cores are interrupted")
        group.equal([console.by_core.get(i) for i in range(ncores)], [bytes([0x30 + i]) for i in range(ncores)],
                    f"ipi, {ncores} cores: device callbacks get the index of the accessing core")
        group.equal([cpu.sleeping for cpu in machine.cores[1:]], ['wfi'] * (ncores - 1), f"ipi, {ncores} cores: the workers sleep")
        group.equal(words("ready")[1], 1 << IPI_IRQ, f"ipi, {ncores} cores: workers ran their own start code")


def test_events(group, out):
    """SEV on one core wakes the cores that wait in WFE."""
    machine, elf, console = start(out, "sev", """
    cmp r7, #0
    beq sender
1:  wfe                             @ the event register is clear after reset: sleep
    ldr r0, =go
    ldr r0, [r0]
    cmp r0, #0
    beq 1b
    ldr r0, =woke
    lsls r2, r7, #2
    movs r1, #1
    str r1, [r0, r2]
2:  wfi
    b 2b
sender:
    ldr r1, =300                    @ give the others time to fall asleep
3:  subs r1, #1
    bne 3b
    ldr r0, =go
    movs r1, #1
    str r1, [r0]
before_sev:
    sev
    ldr r0, =woke
4:  ldr r1, [r0, #4]
    ldr r2, [r0, #8]
    tst r1, r2
    beq 4b
    movs r0, #0
    EXIT
    .bss
go: .space 4
woke: .space 12
""", 3)
    group.equal(machine.run(5000, until=elf.symbol("before_sev")), 'until', "events: core 0 reaches SEV")
    group.equal([cpu.sleeping for cpu in machine.cores], [False, 'wfe', 'wfe'], "events: the other cores sleep in WFE")
    finish(group, "events", machine, console)
    group.equal([machine.read32(elf.symbol("woke") + 4 * i) for i in (1, 2)], [1, 1], "events: SEV woke both of them")
    boss = machine.cores[0]
    group.equal(machine.run(50), 'max_steps', "events: core 0 is in its final loop, the others sleep in WFI")
    steps, boss.halted = boss.steps, True
    group.equal((machine.run(50), boss.steps), ('idle', steps), "events: a running core can be halted; now nothing can go on")


def test_private_scs(group, out):
    """Every core has its own SysTick and NVIC; a halted core does nothing until it is released."""
    machine, elf, console = start(out, "ticks", """
    movs r1, #20
    muls r1, r7, r1
    adds r1, #50 - 1                @ period: 50 clocks on core 0, 70 on core 1, 90 on core 2
    ldr r0, =SYST_CSR
    str r1, [r0, #4]
    movs r1, #0
    str r1, [r0, #8]
    movs r1, #7
enable:
    str r1, [r0]
1:  wfi
    b 1b
systick:
    ldr r0, =SMP
    ldr r1, [r0]
    lsls r1, r1, #2
    ldr r0, =ticks
    ldr r2, [r0, r1]
    adds r2, #1
    str r2, [r0, r1]
    bx lr
    .bss
ticks: .space 12
""", 3)
    cores = machine.cores
    cores[2].halted = True
    group.equal(machine.run(100, until=elf.symbol("enable")), 'until', "private SCS: core 0 reaches the enable")
    enabled = machine.steps + 1                     # the step in which cores 0 and 1 enable their SysTick
                                                    # 코어 0과 1이 각각 SysTick을 켜는 단계
    machine.run(enabled + 50 * 60 + 25 - machine.steps)
    ticks = [machine.read32(elf.symbol("ticks") + 4 * i) for i in range(3)]
    group.equal(ticks, [60, (50 * 60 + 25) // 70, 0], "private SCS: SysTick periods of 50 and 70 clocks, core 2 halted")
    group.equal([cpu.cycles for cpu in cores], [machine.steps] * 3, "private SCS: the clocks of all cores stay aligned")
    group.equal((cores[2].steps, cores[2].pc), (0, elf.symbol("reset")), "private SCS: the halted core has executed nothing")
    group.check(cores[0].steps < machine.steps and cores[0].sleeping == 'wfi', "private SCS: a sleeping core executes nothing")
    cores[2].halted = False
    machine.run(500)
    group.equal(machine.read32(elf.symbol("ticks") + 8), (500 - enabled) // 90, "private SCS: the released core starts and ticks")
    machine.set_schedule('random')
    before = sum(cpu.cycles for cpu in cores) - machine.steps
    machine.run(5000)
    group.equal(sum(cpu.cycles for cpu in cores) - machine.steps, before,
                "private SCS: in the random schedule a step is one clock of one core, also while all cores sleep")


def test_late_sleeper(group, out):
    """A core that is woken but has not had its turn yet: the machine is not idle."""
    lost = []
    for seed in range(1, 31):
        machine, elf, _ = start(out, "late", f"""
    cmp r7, #0
    beq boss
    ldr r0, =NVIC_ISER
    movs r1, #1 << {IPI_IRQ}
    str r1, [r0]
    ldr r0, =ready
    str r1, [r0]
1:  wfi
    ldr r0, =done
    ldr r1, [r0]
    adds r1, #1
    str r1, [r0]
    b 1b
boss:
    ldr r0, =ready
2:  ldr r1, [r0]
    cmp r1, #0
    beq 2b
    movs r1, #100                   @ give core 1 time to fall asleep
3:  subs r1, #1
    bne 3b
    ldr r5, =SMP
    movs r1, #2
    str r1, [r5, #8]                @ wake it, and sleep before it has moved
    wfi
    b .
irq{IPI_IRQ}:
    bx lr
    .bss
ready: .space 4
done: .space 4
""", 2, schedule='random', seed=seed)
        if machine.run(100000) != 'idle' or machine.read32(elf.symbol("done")) != 1:
            lost.append(seed)
        clocks = sum(cpu.cycles for cpu in machine.cores)
    group.equal(lost, [], "late sleeper: with every seed core 1 handles its interrupt before run() reports 'idle'")
    group.equal(clocks, machine.steps, "late sleeper: in the random schedule a step is one clock of one core, asleep or not")


OBSERVER = """
reset:
    ldr r0, =SHPR3
    ldr r1, =0x00C00000             @ PendSV at the lowest priority
    str r1, [r0]
    SYSTICK 97
    movs r5, #0                     @ checksum of all the counter values that were seen
    ldr r4, =ticks
loop:
    wfi                             @ sleeps until the tick; its handler and PendSV run first
    bl observe
    cpsid i
    wfi                             @ sleeps, but the handlers have to wait
    bl observe
    cpsie i
    wfe                             @ the event register is set: does not sleep
    bl observe
    ldr r0, [r4]
    cmp r0, #40
    blo loop
    EXIT r5
observe:                            @ r5 = r5 * 33 + (SYST_CVR << 8) + ticks + switches
    ldr r0, =SYST_CSR
    ldr r1, [r0, #8]
    lsls r1, r1, #8
    ldr r2, [r4]
    adds r1, r1, r2
    ldr r2, [r4, #4]
    adds r1, r1, r2
    lsls r2, r5, #5
    adds r5, r5, r2
    adds r5, r5, r1
    bx lr
systick:
    ldr r0, =ticks
    ldr r1, [r0]
    adds r1, #1
    str r1, [r0]
    ldr r0, =ICSR
    ldr r1, =PENDSVSET
    str r1, [r0]
    bx lr
pendsv:
    ldr r0, =ticks
    ldr r1, [r0, #4]
    adds r1, #1
    str r1, [r0, #4]
    bx lr
    .bss
ticks: .space 8                     @ ticks, switches
"""


def test_run_paths(group, out):
    """However the machine is driven - fast path, trace hook, single steps, more cores - the program sees the
    same clock.  The program sleeps most of the time, so this covers the skipping of idle time."""
    elf_path = harness.assemble(out, "smp_observer", program(OBSERVER))

    def sliced(machine):
        while machine.exit_code is None and machine.steps < 10000:
            end = machine.steps + 7
            if machine.run(7) == 'max_steps' and machine.steps != end:
                raise RuntimeError(f"run(7) has made {machine.steps - end + 7} steps")

    def stepped(machine):
        while machine.exit_code is None and machine.steps < 10000:
            machine.step()

    def to_address(machine):
        for _ in range(10000):                      # every arrival takes at least one step
                                                    # 한 번 도착할 때마다 적어도 한 단계가 걸린다.
            if machine.run(10000, until=machine.elfs[0].symbol("loop")) != 'until':
                return
        raise RuntimeError("run(until=...) does not leave the address")

    def traced(machine):
        machine.trace = lambda core, pc, text: None
        machine.run(10000)

    drivers = {"run()": lambda machine: machine.run(10000), "run() with a trace hook": traced, "run(7) again and again": sliced,
               "step()": stepped, "run() from one 'until' address to the next": to_address,
               "run() with a callable 'until'": lambda machine: machine.run(10000, until=lambda m: m.exit_code is not None)}
    machines = [(name, 1, 'lockstep', drive) for name, drive in drivers.items()] + \
               [("run() with a second, halted core", 2, 'lockstep', drivers["run()"]),
                ("run(7) again and again with a second, halted core", 2, 'lockstep', sliced),
                ("the random schedule with one core", 1, 'random', drivers["run()"])]
    results = []
    for name, ncores, schedule, drive in machines:
        machine, elf, _ = harness.machine_for(elf_path, ncores, schedule=schedule)
        cpu = machine.cores[0]
        for other in machine.cores[1:]:
            other.halted = True
        drive(machine)
        results.append((machine.exit_code, cpu.cycles, cpu.steps, machine.steps, cpu.regs[:], cpu.xpsr))
        if name == "run()":
            ticks = [machine.read32(elf.symbol("ticks") + 4 * i) for i in (0, 1)]
            group.check(ticks == [40, 40] and 97 * 40 < cpu.cycles < 97 * 41 and cpu.steps < cpu.cycles / 2,
                        f"run paths: 40 ticks of 97 clocks, mostly asleep ({ticks}, {cpu.cycles} clocks, {cpu.steps} steps)")
        else:
            group.equal(results[-1], results[0], f"run paths: {name} gives the same clock and the same registers as run()")


CYCLES = """
reset:
    movs r0, #1                     @ 1
call:
    svc #0                          @ 1, exception entry 16 | 15
    ldr r1, =0x20000100             @ 2
    str r0, [r1]                    @ 2
    ldrb r2, [r1]                   @ 2
    ldr r3, =finish + 1             @ 2
    mov lr, r3                      @ 1
    push {r4, r5, lr}               @ 1 + 3
    bl leaf                         @ 4 | 3
    cmp r0, #0                      @ 1
    beq never                       @ 1 (not taken)
    bne taken                       @ 3 | 2 (taken)
never:
    nop
taken:
    b over                          @ 3 | 2
    nop
over:
    mrs r3, primask                 @ 4 | 3
    stmia r1!, {r2, r3}             @ 1 + 2
    muls r2, r0, r2                 @ 1
    pop {r4, r5, pc}                @ 4 + 3 | 3 + 3
finish:
    b .
leaf:
    adds r0, #1                     @ 1
    bx lr                           @ 3 | 2
svcall:
    bx lr                           @ 3 | 2
"""


def test_cycles(group, out):
    """The cycle-weighted schedule charges the instruction times of the Cortex-M0 / M0+ manuals."""
    elf_path = harness.assemble(out, "smp_cycles", program(CYCLES))
    for name, options, cycles in (("Cortex-M0", {}, 65), ("Cortex-M0+", {'vtor': True}, 57)):
        machine, elf, _ = harness.machine_for(elf_path, schedule='cycles', **options)
        cpu, clock = machine.cores[0], {}
        machine.trace = lambda core, pc, text: clock.setdefault(pc, cpu.cycles)
        group.equal(machine.run(1000, until=elf.symbol("finish")), 'until', f"cycles, {name}: reaches the end")
        group.equal((cpu.steps, cpu.cycles, machine.steps), (20, cycles, cycles),
                    f"cycles, {name}: 20 instructions and one exception entry take {cycles} cycles")
        group.equal(clock[elf.symbol("svcall")] - clock[elf.symbol("call")], 16 if options else 17,
                    f"cycles, {name}: the first handler instruction runs after the entry sequence")
    for handler, bit in (("nmi", 31), ("pendsv", 28), ("systick", 26)):
        path = harness.assemble(out, "smp_entry_" + handler, program(f"""
reset:
    ldr r0, =ICSR
    ldr r1, =1 << {bit}
pend:
    str r1, [r0]                    @ 2 cycles
    b .
{handler}:
    b .
"""))
        for name, options, entry in (("Cortex-M0", {}, 16), ("Cortex-M0+", {'vtor': True}, 15)):
            machine, elf, _ = harness.machine_for(path, schedule='cycles', **options)
            clock = {}
            machine.trace = lambda core, pc, text: clock.setdefault(pc, machine.steps)
            machine.run(60)
            group.equal(clock.get(elf.symbol(handler), 0) - clock[elf.symbol("pend")], 2 + entry,
                        f"cycles, {name}: STR to ICSR and the entry of {handler}")
    machine, elf, _ = harness.machine_for(elf_path, 2, schedule='cycles')
    machine.run(40)
    group.equal([(cpu.cycles, cpu.pc) for cpu in machine.cores], [(40, machine.cores[0].pc)] * 2,
                "cycles: two cores running the same code stay aligned cycle by cycle")


def run(out, quick):
    return harness.run_tests("multi-core and schedules", out, test_race, test_determinism, test_visibility, test_ipi,
                             test_events, test_private_scs, test_late_sleeper, test_run_paths, test_cycles)

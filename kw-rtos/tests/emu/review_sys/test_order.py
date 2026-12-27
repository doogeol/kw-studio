"""Schedules: who runs when, who sees what, and does it matter how the host drives the machine?"""
import itertools
import random
import struct

import harness

from . import common, refmodel
from .common import RAM, Group

SMP_BASE, SHARED = 0x40001000, RAM + 0x100
SMP_FILES = ["smp_start.S"]


# ---- random programs against the reference model --------------------------------------------------------------
# ---- 무작위 프로그램을 참조 모델과 비교

def random_program(rng, units=220):
    """Halfwords of an endless loop of arithmetic, accesses to shared memory, calls and branches.  r0-r3 hold data,
    r4-r6 point to shared memory, r7 is a small offset.  Ends with a leaf function that BL units call."""
    low = lambda: rng.randrange(4)  # noqa: E731
    data = lambda: rng.choice((0, 1, 2, 3, 8, 9, 10, 11, 12))  # noqa: E731
    code = []
    for _ in range(units):
        kind = rng.randrange(19)
        if kind == 0:
            unit = [rng.randrange(3) << 11 | rng.randrange(32) << 6 | low() << 3 | low()]          # shift by immediate
                # 즉시값만큼 시프트한다.
        elif kind == 1:
            unit = [0x1800 | rng.randrange(4) << 9 | low() << 6 | low() << 3 | low()]              # ADDS / SUBS
                # ADDS / SUBS 명령
        elif kind == 2:
            unit = [0x2000 | rng.randrange(4) << 11 | low() << 8 | rng.randrange(256)]             # imm8 forms
                # imm8 형식
        elif kind in (3, 4):
            unit = [0x4000 | rng.randrange(16) << 6 | low() << 3 | low()]                          # data processing
                # 데이터 처리
        elif kind == 5:
            d, m = data(), data()
            unit = [rng.choice((0x4400, 0x4600)) | (d & 8) << 4 | m << 3 | d & 7]                  # ADD, MOV high
                # 상위 레지스터를 쓰는 ADD와 MOV
            if d > 7 or m > 7:
                unit += [0x4500 | (d & 8) << 4 | m << 3 | d & 7]                                   # CMP high
                    # 상위 레지스터를 쓰는 CMP
        elif kind in (6, 7, 8):                                                                    # immediate offset
            # 즉시값 오프셋
            size, scale = rng.choice(((0x6000, 1), (0x7000, 4), (0x8000, 2)))
            unit = [size | rng.randrange(2) << 11 | rng.randrange(4) * scale << 6 | rng.randrange(4, 7) << 3 | low()]
        elif kind in (9, 10):
            unit = [0x5000 | rng.randrange(8) << 9 | 7 << 6 | rng.randrange(4, 7) << 3 | low()]    # register offset
                # 레지스터 오프셋
        elif kind == 11:
            regs = rng.randrange(1, 16)
            unit = [0xB400 | rng.randrange(2) << 8 | regs]                                         # PUSH, use, POP
                # PUSH로 저장한 뒤 사용하고 POP으로 복원한다.
            unit += [0x9800 | low() << 8, 0xB000 | unit[0] >> 8 & 1, 0xBC00 | regs]
            if not unit[0] & 0x100:
                del unit[2]
            else:
                unit[2], unit[3] = unit[3], unit[2]                                                # LR is on top
                    # 맨 위에 LR이 있다.
        elif kind == 12:
            regs, n = rng.randrange(1, 16), rng.randrange(4, 7)                                    # STM / LDM, undo
                # STM / LDM 실행 후 원상복구
            unit = [0xC000 | rng.randrange(2) << 11 | n << 8 | regs, 0x3800 | n << 8 | 4 * regs.bit_count()]
        elif kind == 13:
            unit = [rng.choice((0xB200, 0xB240, 0xB280, 0xB2C0, 0xBA00, 0xBA40, 0xBAC0)) | low() << 3 | low()]
        elif kind == 14:
            unit = rng.choice(([0xBF00], [0xF3BF, 0x8F5F], [0xF3BF, 0x8F4F], [0xF3BF, 0x8F6F], [0xBF10], [0xBF40]))
        elif kind == 15:
            unit = [rng.choice((0x4800, 0xA000, 0xA800)) | low() << 8 | rng.randrange(16)]         # LDR literal, ADR
                # 리터럴 LDR과 ADR
        elif kind == 16:
            unit = ['BL']
        else:
            unit = [('B', rng.randrange(14), rng.randrange(1, 5))]                                 # skip 1-4 units
                # 1~4단위 건너뛴다.
        code.append(unit)
    size = [2 if unit == ['BL'] else len(unit) for unit in code]
    start = list(itertools.accumulate(size, initial=0))
    leaf, words = start[-1] + 1, []
    for i, unit in enumerate(code):
        if unit == ['BL']:
            offset = 2 * (leaf - start[i]) - 4
            unit = [0xF000 | offset >> 12, 0xF800 | offset >> 1 & 0x7FF]
        elif isinstance(unit[0], tuple):
            _, cond, skip = unit[0]
            unit = [0xD000 | cond << 8 | start[min(i + 1 + skip, len(code))] - start[i] - 2 & 0xFF]
        words += unit
    words += [0xE000 | -(start[-1] + 2) & 0x7FF, 0x3000 | rng.randrange(256), 0x4770]              # B start; leaf
        # B start로 분기하는 말단 코드
    words += [rng.getrandbits(16) for _ in range(64 + len(words) % 2)]                             # literals
        # 리터럴 목록
    return struct.pack(f"<{len(words)}H", *words), start


def test_random_programs(out, quick):
    group = Group("schedules vs reference model")
    steps, total = 1500 if quick else 6000, 0
    for seed in range(10 if quick else 60):
        rng = random.Random(seed)
        image, starts = random_program(rng)
        ncores = 1 + seed % 4
        for schedule in ('lockstep', 'cycles', 'random'):
            machine = common.Machine(ncores, schedule=schedule, seed=seed)
            machine.map_rom(0, struct.pack("<2I", RAM + 0x1000, 0x101) + bytes(0xF8) + image)
            machine.map_ram(RAM, 0x1000)
            machine.write_bytes(SHARED, rng.randbytes(64))
            machine.reset()
            for cpu in machine.cores:
                cpu.regs[:13] = [rng.getrandbits(32) for _ in range(4)] + [SHARED + 4 * rng.randrange(8) for _ in range(3)] + \
                    [4 * rng.randrange(4)] + [rng.getrandbits(32) for _ in range(5)]
                cpu.sp, cpu.pc = RAM + 0x1000 - 0x100 * cpu.index, 0x100 + 2 * rng.choice(starts[:-1])
            memory = refmodel.Memory({0: machine.read_bytes(0, 0x100 + len(image)), RAM: machine.read_bytes(RAM, 0x1000)})
            model, trace = [refmodel.Core(memory, cpu.regs) for cpu in machine.cores], []
            machine.trace = lambda core, pc, text: trace.append((core, pc))
            for _ in range(steps):
                machine.step()
            if schedule == 'random':
                wrong = refmodel.replay(model, trace)
            else:
                want = refmodel.run(model, schedule, steps)
                wrong = next((i for i, (a, b) in enumerate(itertools.zip_longest(trace, want)) if a != b), None)
            same = [core.r for core in model] == [cpu.regs for cpu in machine.cores] and \
                memory.regions[RAM] == machine.read_bytes(RAM, 0x1000) and \
                [(core.n, core.z, core.c, core.v) for core in model] == [tuple(map(int, cpu.flags)) for cpu in machine.cores]
            group.check(wrong is None and same, f"seed {seed}, {ncores} cores, {schedule}: first different instruction {wrong}, "
                        f"registers, flags and memory {'equal' if same else 'differ'}")
            total += len(trace)
    group.note(f"{total} instructions compared")

    # Is the comparison sensitive to the order of the cores?  The model run in the order 3, 2, 1, 0 has to differ.
    # 비교가 코어 순서에 민감한지 본다. 모델을 3, 2, 1, 0 순서로 실행하면 결과가 달라야 한다.
    differs = 0
    for seed in range(10):
        rng = random.Random(1000 + seed)
        image, starts = random_program(rng)
        rom, ram = struct.pack("<2I", RAM + 0x1000, 0x101) + bytes(0xF8) + image, bytes(0x100) + rng.randbytes(64) + bytes(0xEC0)
        begin, results = [0x100 + 2 * rng.choice(starts[:-1]) for _ in range(4)], []
        for order in (1, -1):
            memory = refmodel.Memory({0: rom, RAM: ram})
            cores = [refmodel.Core(memory, [i, 1, 2, 3, SHARED, SHARED + 4, SHARED + 8, 4, 0, 0, 0, 0, 0,
                                            RAM + 0x1000 - 0x100 * i, 0, begin[i]]) for i in range(4)]
            refmodel.run(cores[::order], 'lockstep', 2000)
            results.append((memory.regions[RAM], [core.r for core in cores]))
        differs += results[0] != results[1]
    group.check(differs >= 8, f"the order of the cores shows in the result of {differs} of 10 random programs")
    return group


# ---- interrupts between cores, private registers ----------------------------------------------------------------
# ---- 코어 간 인터럽트와 코어별 레지스터

def test_ipi_latency(out, quick):
    """An interrupt sent in step n is taken in step n by a core that comes later in the step, in step n + 1 by the others."""
    group = Group("IPI latency")
    image = struct.pack("<2I", RAM + 0x1000, 0x401) + struct.pack("<I", 0x301) * 46
    image += bytes(0x300 - len(image)) + struct.pack("<2H", 0x3601, 0x4770)       # handler: ADDS r6, #1; BX lr
        # 핸들러는 ADDS r6, #1 뒤에 BX lr을 실행한다.
    image += bytes(0x400 - len(image)) + struct.pack("<H", 0xBF00) * 0x200
    image += struct.pack("<H", 0x6008) + struct.pack("<H", 0xBF00) * 0x200        # the sender: STR r0, [r1] in a NOP sled
        # 송신자는 연속된 NOP 사이에서 STR r0, [r1]을 실행한다.
    send_at = 0x400 + 2 * 0x200
    for schedule, entry, own in (('lockstep', 0, 1), ('cycles', 16, 2)):
        for sender, target in itertools.product(range(4), repeat=2):
            machine = common.Machine(4, schedule=schedule)
            machine.map_rom(0, image)
            machine.map_ram(RAM, 0x1000)
            common.devices.Smp(SMP_BASE, irq=9).attach(machine)
            machine.reset()
            for cpu in machine.cores:
                cpu.enabled |= 1 << 16 + 9
                cpu.regs[0], cpu.regs[1] = 1 << target, SMP_BASE + 8
            machine.cores[sender].pc = send_at - 2 * 20
            when = {}
            machine.trace = lambda core, pc, text: when.setdefault((core, pc), machine.steps)
            machine.run(80)
            sent = when[sender, send_at]
            took = {core: step - sent for (core, pc), step in when.items() if pc == 0x300}
            want = entry + (0 if target > sender else own if target == sender else 1)
            group.equal(took, {target: want}, f"{schedule}: core {sender} interrupts core {target}: handler after so many steps")
            group.equal([cpu.regs[6] for cpu in machine.cores], [int(i == target) for i in range(4)], f"{schedule}: taken once")
    return group


def test_private_registers(out, quick):
    group = Group("private system registers")
    path = common.compile_c(out, "scs", SMP_FILES + ["scs.c"], "smp.ld")
    for schedule, seed in (('lockstep', 1), ('cycles', 1), ('random', 1), ('random', 5)):
        machine = common.Machine(4, vtor=True, mpu=True, unprivileged=True, schedule=schedule, seed=seed)
        machine.map_rom(0, 0x8000)
        machine.map_ram(RAM, 0x4000)
        common.devices.Console().attach(machine)
        common.devices.Smp(SMP_BASE).attach(machine)
        elf = machine.load_elf(path)
        machine.reset()
        group.equal((machine.run(1_000_000), machine.exit_code), ('exit', 0), f"{schedule}: the program finishes")
        count, table = elf.sizes["registers"] // 4, elf.symbol("registers")
        for core in range(4):
            row = lambda name: [machine.read32(elf.symbol(name) + 4 * (24 * core + i)) for i in range(count)]  # noqa: E731, B023
            for i, (wrote, saw) in enumerate(zip(row("written"), row("seen"))):
                address = machine.read32(table + 4 * i)
                if address == 0xE000ED9C:
                    wrote |= core + 1             # MPU_RBAR reads back with the region number
                                                  # MPU_RBAR를 다시 읽으면 영역 번호도 나온다.
                group.equal(saw, wrote, f"{schedule}: core {core}, register {address:#x} after all cores have written theirs")
            group.equal([machine.read32(elf.symbol("special") + 12 * core + 4 * i) for i in range(3)], [0, 0, 0],
                        f"{schedule}: core {core}: PSP, PRIMASK and IPSR are its own")
    return group


# ---- all ways to drive a machine that sleeps most of the time ----------------------------------------------------
# ---- 대부분의 시간을 잠든 상태로 보내는 머신의 모든 실행 방식

SLEEPY = """
    .syntax unified
    .cpu cortex-m0
    .thumb
    .word 0x20001000, reset + 1
    .rept 9
    .word bad + 1
    .endr
    .word mix + 1, bad + 1, bad + 1, mix + 1, mix + 1       @ SVCall, PendSV, SysTick
    .word mix + 1                                           @ IRQ0: IPI
    .rept 31
    .word bad + 1
    .endr
bad:                                @ a fault here is a lockup: it ends the run loudly
    udf #0
mix:                                @ every handler: checksum = checksum * 5 + SYST_CVR + IPSR
    ldr r0, =0xE000E010
    ldr r1, [r0, #8]
    mrs r2, ipsr
    adds r1, r1, r2
    ldr r3, [r4]
    lsls r2, r3, #2
    adds r3, r3, r2
    adds r3, r3, r1
    str r3, [r4]
    ldr r3, [r4, #4]                @ number of interrupts
    adds r3, #1
    str r3, [r4, #4]
    bx lr
reset:
    ldr r0, =0x40001000
    ldr r7, [r0]                    @ core number
    lsls r1, r7, #8
    mov r2, sp
    subs r2, r2, r1
    mov sp, r2
    ldr r4, =0x20000100             @ r4: this core's checksum and interrupt counter
    lsls r1, r7, #3
    adds r4, r4, r1
    ldr r0, =0xE000E100
    movs r1, #1
    str r1, [r0]
    ldr r0, =0xE000ED20             @ PendSV lowest, SysTick at 0x40
    ldr r1, =0x40C00000
    str r1, [r0]
    ldr r5, =table
    lsls r1, r7, #2
    ldr r5, [r5, r1]
    bx r5
    .ltorg
    .balign 4
table:
"""


def sleepy_program(rng, ncores):
    """Every core loops over its own random list of naps, interrupts and events."""
    lines = [SLEEPY] + [f"    .word core{i} + 1" for i in range(ncores)]
    for core in range(ncores):
        ticks = core == 0 or rng.random() < 0.7
        lines += [f"core{core}:", "    ldr r6, =0xE000E010"]
        if ticks:
            lines += [f"    ldr r1, ={rng.choice((3, 17, 60, 250, 999))}", "    str r1, [r6, #4]", "    str r1, [r6, #8]",
                      f"    movs r1, #{rng.choice((7, 7, 7, 5))}", "    str r1, [r6]"]
        lines += [f"loop{core}:"]
        for _ in range(rng.randrange(3, 14)):
            lines += rng.choice((
                ["    wfi"], ["    wfi"], ["    wfe"], ["    sev"], ["    nop"] * rng.randrange(1, 20),
                ["    cpsid i", "    wfi", "    ldr r1, [r6, #8]", "    adds r5, r5, r1", "    cpsie i"],
                ["    cpsid i", "    wfe", "    cpsie i"],
                ["    ldr r0, =0x40001008", f"    movs r1, #{rng.randrange(1 << ncores)}", "    str r1, [r0]"],
                ["    ldr r0, =0xE000ED04", "    ldr r1, =1 << 28", "    str r1, [r0]"],
                ["    svc #0"], ["    ldr r1, [r6]", "    adds r5, r5, r1"],
                [f"    ldr r1, ={rng.choice((2, 9, 100, 700))}", "    str r1, [r6, #4]"],
                ["    ldr r0, =0xE000ED10", f"    movs r1, #{rng.choice((0, 0, 0x10, 0x10, 2))}", "    str r1, [r0]"]))
        lines += [f"    b loop{core}", "    .ltorg"]
    return "\n".join(lines) + "\n"


def test_drivers(out, quick):
    """run(), with and without 'until' and trace hook, in slices, and step(): the same program sees the same clock."""
    group = Group("ways to drive a sleeping machine")
    slept = total = idle = 0
    for seed in range(12 if quick else 80):
        rng = random.Random(seed)
        ncores, schedule = 1 + seed % 4, ('lockstep', 'cycles', 'lockstep', 'random')[seed // 4 % 4]
        path = harness.assemble(out, f"sleepy_{seed}", sleepy_program(rng, ncores), "SECTIONS { .text 0 : { *(.text) } }")
        budget = 3000 if quick else 12000

        def boot():
            machine = common.Machine(ncores, schedule=schedule, seed=seed)
            machine.map_rom(0, 0x4000)
            machine.map_ram(RAM, 0x1000)
            common.devices.Smp(SMP_BASE).attach(machine)
            machine.load_elf(path)
            machine.reset()
            return machine

        def state(machine):
            for cpu in machine.cores:
                cpu._st_sync()                    # SysTick is evaluated lazily; bring it up to date before looking
                                                  # SysTick은 필요할 때 계산하므로 확인 전에 최신 상태로 갱신한다.
            return [(common.core_state(cpu), cpu.cycles, cpu.steps, cpu.st_csr, cpu.st_cvr) for cpu in machine.cores], \
                machine.steps, machine.read_bytes(RAM, 0x1000)

        first = boot()
        reason = first.run(budget)
        steps, want = first.steps, state(first)
        slept += sum(cpu.cycles - cpu.steps for cpu in first.cores)
        total += sum(cpu.cycles for cpu in first.cores)
        idle += reason == 'idle'

        def stepping(machine):
            for _ in range(steps):
                machine.step()

        def slices(machine):
            cuts = random.Random(seed)
            while machine.steps < steps:
                machine.run(min(cuts.choice((1, 2, 5, 40, 333)), steps - machine.steps))

        def traced(machine):                      # has to end in the same step, also when that is before the budget is used up
                                                  # 허용량을 다 쓰기 전이라도 같은 단계에서 끝나야 한다.
            machine.trace = lambda core, pc, text: None
            group.equal(machine.run(budget), reason, f"seed {seed}: the reason why run() ends with a trace hook")

        for name, drive in (("step()", stepping), ("run() in slices", slices), ("run() with a trace hook", traced),
                            ("run() with a callable", lambda machine: machine.run(steps, until=lambda m: False)),
                            ("run() with an address that is never reached", lambda machine: machine.run(steps, until=0x3FF0))):
            machine = boot()
            drive(machine)
            got = state(machine)
            group.check(got == want, f"seed {seed}, {ncores} cores, {schedule}: {name} differs from run() after {steps} steps "
                        f"({reason}): {got[1]} steps, clocks {[row[1] for row in got[0]]} instead of {[row[1] for row in want[0]]}")
    group.note(f"{total} core clocks, {100 * slept // total} % of them asleep; {idle} programs ended with all cores asleep for good")
    return group


def test_until(out, quick):
    """README: 'until': an address reached by core 0; machine.run(): 'calling run() again continues past an until address'."""
    group = Group("run(until=address)")
    loop = struct.pack("<2I", RAM + 0x1000, 0x101) + bytes(0xF8) + struct.pack("<4H", 0x3001, 0xBF00, 0xBF00, 0xE7FB)

    def boot(ncores, schedule, seed):
        machine = common.Machine(ncores, schedule=schedule, seed=seed)
        machine.map_rom(0, loop)
        machine.map_ram(RAM, 0x1000)
        machine.reset()
        return machine
    for schedule, ncores in itertools.product(('lockstep', 'cycles', 'random'), (1, 2, 4)):
        machine = boot(ncores, schedule, 5)       # ADDS r0, #1; NOP; NOP; B: every pass over the address adds one
                                                  # ADDS r0, #1, NOP, NOP, B 순으로 실행해 주소를 지날 때마다 1씩 더한다.
        counts = [machine.run(1000, until=0x100) and machine.cores[0].regs[0] for _ in range(12)]
        group.equal(counts, list(range(1, 13)), f"{schedule}, {ncores} cores: each run() goes on past the address and "
                    "stops at the next arrival")
        traces = []
        for until in (None, 0x104):
            machine, trace = boot(ncores, schedule, 5), []
            machine.trace = lambda core, pc, text, log=trace: log.append((core, pc))
            while machine.steps < 400:
                machine.run(400 - machine.steps, until=until)
            traces.append(trace)
        wrong = next((i for i, (a, b) in enumerate(zip(*traces)) if a != b), None)
        group.equal(wrong, None, f"{schedule}, {ncores} cores: stopping at an address on the way does not change the "
                    "interleaving; first different instruction")
        states = []
        for until in (None, 0x104):               # without a trace hook the machine takes another loop
                                                  # 추적 훅이 없으면 머신이 다른 루프를 돈다.
            machine = boot(ncores, schedule, 5)
            while machine.steps < 400:
                machine.run(400 - machine.steps, until=until)
            states.append([(cpu.steps, cpu.regs[:]) for cpu in machine.cores])
        group.equal(states[1], states[0], f"{schedule}, {ncores} cores: nor does it without a trace hook; steps and registers")
    return group


def run(out, quick):
    return [test_random_programs(out, quick), test_ipi_latency(out, quick), test_private_registers(out, quick),
            test_drivers(out, quick), test_until(out, quick)]

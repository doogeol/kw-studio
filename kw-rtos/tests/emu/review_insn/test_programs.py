"""Random programs, hundreds of instructions each, against the reference interpreter.

A program lies in RAM and may overwrite itself.  It is made of all instruction classes, loads pointers and boundary
values from a literal pool, calls itself with BL, changes stacks and privilege with MSR CONTROL and calls SVC.  The
HardFault handler goes on after the faulting instruction (or at the start of the program when the PC was wild), so a
program survives its bad accesses.  Each program runs through Machine.run(), and some also through Machine.step(), with
a trace hook and in the cycle-weighted schedule: the architectural result has to be the same.
"""
import os
import random
import struct

from . import refmodel
from .world import RAM, SETUP, SETUP_SIZE, Core, Outside, Report, World, any_value, boundary, harness, outcome

RAM_SIZE, PROGRAM, LENGTH, POOL = 0x1000, RAM + 0x800, 64, 32
HANDLERS = f"""
    .syntax unified
    .cpu cortex-m0
    .thumb
    .equ PROGRAM, {PROGRAM:#x}
    .equ PROGRAM_SIZE, {2 * LENGTH}
    .word {SETUP + SETUP_SIZE:#x}, spin + 1, spin + 1, hardfault + 1
    .rept 7
    .word spin + 1
    .endr
    .word svcall + 1
    .rept 36
    .word spin + 1
    .endr
spin:
    nop
    b     spin
    .macro FRAME                    @ r0 = the exception frame, on the stack that LR (EXC_RETURN) names
    movs  r0, #4
    mov   r1, lr
    tst   r0, r1
    mrs   r0, msp
    beq   1f
    mrs   r0, psp
1:
    .endm
svcall:                             @ r0 of the caller = the number in the SVC instruction
    FRAME
    ldr   r1, [r0, #24]
    subs  r1, #2
    ldrb  r1, [r1]
    str   r1, [r0]
    bx    lr
hardfault:
    FRAME
    ldr   r1, [r0, #24]
    ldr   r2, =PROGRAM
    ldr   r3, =PROGRAM_SIZE
    subs  r1, r1, r2
    cmp   r1, r3
    blo   2f
    movs  r1, #0
    subs  r1, #2
2:  adds  r1, r1, r2
    adds  r1, #2
    str   r1, [r0, #24]
    ldr   r1, [r0, #28]             @ and with the T bit set
    movs  r2, #1
    lsls  r2, r2, #24
    orrs  r1, r2
    str   r1, [r0, #28]
    bx    lr
    .ltorg
"""
RARE = {'BX', 'BLX', 'UDF_T1', 'BKPT', 'SVC', 'ADD_SP_reg_T2', 'CPS'}
NEVER = {'hint'}                                  # without WFI and WFE: a program would end early
                                                  # 프로그램이 일찍 끝날 수 있어 WFI와 WFE는 뺀다.


def classes():
    """{instruction name: its 16-bit encodings} for everything the manual defines."""
    result = {}
    for hw in range(0xE800):
        try:
            result.setdefault(refmodel.decode(hw, 16)[0], []).append(hw)
        except (refmodel.Undefined, refmodel.Unpredictable):
            pass
    return result


CLASSES = classes()
COMMON = sorted(set(CLASSES) - RARE - NEVER - {'B_T1', 'B_T2', 'LDR_literal'})


def writes_sp_or_pc(name, hw):
    return name in ('MOV_reg_T1', 'ADD_reg_T2', 'ADD_SP_reg_T1') and hw & 0x87 in (0x85, 0x87)


def random_program(rng):
    """LENGTH halfwords and a literal pool of POOL words."""
    code = []
    while len(code) < LENGTH:
        at, kind = PROGRAM + 2 * len(code), rng.random()
        if kind < 0.14:                           # LDR Rt, =value
                                                  # LDR Rt, =value 명령
            offset = PROGRAM + 2 * LENGTH + 4 * rng.randrange(POOL) - (at + 4 & ~3)
            code.append(0x4800 | rng.randrange(8) << 8 | offset // 4)
        elif kind < 0.22:
            code.append(0xD000 | rng.randrange(14) << 8 | rng.randrange(-24, 24) & 0xFF)
        elif kind < 0.24:
            code.append(0xE000 | rng.randrange(-24, 24) & 0x7FF)
        elif kind < 0.27 and len(code) < LENGTH - 1:
            target = PROGRAM + 2 * rng.randrange(LENGTH)
            offset = (target - at - 4) // 2 & 0xFFFFFF                    # small: I1 = I2 = S, so J1 = J2 = 1
                # 작은 값은 I1 = I2 = S이므로 J1 = J2 = 1이다.
            code += [0xF000 | offset >> 23 << 10 | offset >> 11 & 0x3FF, 0xF800 | offset & 0x7FF]
        elif kind < 0.30 and len(code) < LENGTH - 1:
            sysm = rng.choice((0, 1, 2, 3, 5, 6, 7, 16, 20, 20, 20) + ((8, 9) if rng.random() < 0.1 else ()))
            register = rng.choice((*range(13), 14))
            code += rng.choice(([0xF380 | register, 0x8800 | sysm], [0xF3EF, 0x8000 | register << 8 | sysm]))
        elif kind < 0.31 and len(code) < LENGTH - 1:
            code += rng.choice(([0xF3BF, 0x8F4F], [0xF3BF, 0x8F5F], [0xF3BF, 0x8F6F], [0xF7F0, 0xA000]))
        elif kind < 0.35:
            code.append(rng.choice(CLASSES[rng.choice(sorted(RARE))]))
        elif kind < 0.36:
            code.append(rng.choice((0xBF00, 0xBF10, 0xBF40, 0xBF50)))     # NOP, YIELD, SEV, an unallocated hint
                # NOP, YIELD, SEV, 할당되지 않은 힌트
        else:
            name = rng.choice(COMMON)
            hw = rng.choice(CLASSES[name])
            if not writes_sp_or_pc(name, hw) or rng.random() < 0.1:
                code.append(hw)
    pool = [any_value(rng, 0x800) if rng.random() < 0.6 else RAM + 4 * rng.randrange(0x200) for _ in range(POOL)]
    if rng.random() < 0.3:                        # pointers into the program: it overwrites itself
                                                  # 프로그램 내부를 가리키는 포인터라 자기 자신을 덮어쓴다.
        pool[:4] = [PROGRAM + 4 * rng.randrange(LENGTH // 2) for _ in range(4)]
    return struct.pack(f'<{LENGTH}H{POOL}I', *code, *pool)


def random_start(rng, world):
    core = world.core = Core(world.memory, world.core.extension)
    core.r = [any_value(rng, 0x800) for _ in range(13)]
    core.SP_main, core.SP_process = RAM + RAM_SIZE - 0x40, RAM + 0xC00
    core.LR, core.PC = PROGRAM + 2 * rng.randrange(LENGTH) | 1, PROGRAM
    core.N, core.Z, core.C, core.V, core.SPSEL = (rng.getrandbits(1) for _ in range(5))
    core.nPRIV = int(core.extension and rng.random() < 0.5)
    ram = bytearray(struct.pack(f'<{RAM_SIZE // 4}I', *(any_value(rng, 0x800) for _ in range(RAM_SIZE // 4))))
    program = random_program(rng)
    ram[PROGRAM - RAM:PROGRAM - RAM + len(program)] = program
    return bytes(ram)


def copy_of(world, core):
    """The same state in another world."""
    clone = Core(world.memory, core.extension)
    clone.__dict__.update({k: v.copy() if isinstance(v, (list, set)) else v for k, v in vars(core).items() if k != 'mem'})
    return clone


def run_reference(core, steps, pcs=None):
    for _ in range(steps):
        core.boundary()
        if core.sleeping:
            return
        if pcs is not None:
            pcs.append(core.PC)
        core.step()
        if pcs is not None and core.name == 'fetch':
            pcs.pop()                             # nothing was fetched, so there is nothing to trace
                                                  # 명령을 인출하지 않아 추적할 것이 없다.
    core.boundary()


def run_simulator(world, steps, way, pcs):
    machine, cpu = world.machine, world.cpu
    if way == 'step':
        for _ in range(steps):
            machine.step()
    elif way == 'cycles':
        end = cpu.steps + steps
        machine.set_schedule('cycles')
        while cpu.steps < end and not cpu.sleeping:
            machine.step()
    else:
        machine.trace = (lambda core, pc, text: pcs.append(pc)) if way == 'trace' else None
        machine.run(steps)
    boundary(cpu)


def first_difference(world, start, ram, steps):
    """Name of the instruction after which the two models differ for the first time, and what differs."""
    world.fill(ram)
    world.core = copy_of(world, start)
    world.load(world.core)
    for count in range(steps):
        core = world.core
        pc = core.PC
        want, why = outcome(lambda: run_reference(core, 1))
        got, reason = outcome(lambda: (world.machine.step(), boundary(world.cpu)))
        differences = world.differences() if got == want == 'ok' else {}
        if got != want or differences:
            return (f"{why or core.name}: manual says {want}, simulator: {got}" if got != want else
                    f"{core.name}: wrong {', '.join('memory' if k[0] == '[' else k for k in differences)}"), \
                f"instruction {count} at {pc:#x}: {reason or differences or world.cpu.fault_reason}"
        if got != 'ok':
            break
    return "no difference in single steps", "only the other way of running differs"


def test_programs(out, report, count, steps, seed):
    source, binary = os.path.join(out, 'handlers.S'), os.path.join(out, 'handlers.bin')
    harness.write_if_changed(source, HANDLERS)
    harness.tool('arm-none-eabi-gcc', '-mcpu=cortex-m0', '-c', '-o', binary + '.o', source)
    harness.tool('arm-none-eabi-objcopy', '-O', 'binary', binary + '.o', binary)
    rom = open(binary, 'rb').read()
    rng, executed, ends = random.Random(seed), 0, {}
    for number in range(count):
        ways = ('run', 'step', 'trace', 'cycles') if number % 8 == 0 else ('run',)
        options = {'unprivileged': bool(number & 1)}
        world = World(rom, RAM_SIZE, **options)
        ram = random_start(rng, world)
        start = world.core
        for way in ways:
            world = World(rom, RAM_SIZE, **options)
            world.fill(ram)
            core = world.core = copy_of(world, start)
            world.load(core)
            pcs, traced = [], []
            try:
                want, why = outcome(lambda: run_reference(core, steps, pcs))
            except (Outside, refmodel.ImplementationDefined):
                break
            got, reason = outcome(lambda: run_simulator(world, steps, way, traced))
            report.checks += 1
            executed += len(pcs)
            ends[want] = ends.get(want, 0) + 1
            differences = world.differences() if got == want == 'ok' else {}
            if got != want or differences or way == 'trace' and got == 'ok' and pcs != traced:
                kind, example = first_difference(World(rom, RAM_SIZE, **options), start, ram, steps)
                report.mismatch(kind, f"program {number} of seed {seed}, {way}: {example}")
                break
    report.note(f"{executed} instructions; ends: {', '.join(f'{k} {v}' for k, v in sorted(ends.items()))}")


def run(out, quick, seed=1):
    report = Report("random programs vs manual")
    test_programs(out, report, 400 if quick else 3000, 300, seed)
    return [report]

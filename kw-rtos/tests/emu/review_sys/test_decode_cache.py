"""Decode cache: a decoded instruction must never outlive the bytes it was decoded from.

The oracle for random self-modifying code is the simulator itself with all decode caches emptied before every step: it
decodes each instruction from memory at the moment it runs.  Three deliberately broken versions of the invalidation show
that the comparison would notice.
"""
import random
import struct

import harness

from . import common
from .common import RAM, Group

CODE_SIZE = 0x400
FAULT_HANDLER = """
    .syntax unified
    .cpu cortex-m0
    .thumb
    .equ CODE, 0x20000000
    .word 0x20002000, 0x101, 0x101
    .word hardfault + 1
    .org 0x100
@ Any fault restarts the core at a random halfword of the code area, with a fresh stack and fresh pointers.
@ r8: random state   r9: top of this core's stack   r10: this core's table of pointers and instruction words
hardfault:
    mov r0, r8
    ldr r1, =1664525
    muls r0, r1
    ldr r1, =1013904223
    adds r0, r0, r1
    mov r8, r0
    lsrs r1, r0, #22
    lsrs r1, r1, #1
    lsls r1, r1, #1
    ldr r2, =CODE
    adds r1, r1, r2                 @ the new PC
    mov r2, r9
    subs r2, #32
    mov sp, r2
    str r1, [r2, #24]
    ldr r3, =0x01000000
    str r3, [r2, #28]
    str r0, [r2, #20]               @ LR: random, usually no address of code
    mov r3, r10
    ldmia r3!, {r4, r5, r6, r7}     @ pointers into the code area
    lsrs r0, r0, #28
    lsls r0, r0, #4
    adds r3, r3, r0                 @ one of 16 sets of instruction words for r0-r3
    ldr r0, [r3, #0]
    str r0, [r2, #0]
    ldr r0, [r3, #4]
    str r0, [r2, #4]
    ldr r0, [r3, #8]
    str r0, [r2, #8]
    ldr r0, [r3, #12]
    str r0, [r2, #12]
    bx lr
"""


def instruction(rng):
    """One or two halfwords that are harmless anywhere: data in r0-r3, stores through r4-r7 into the code area."""
    low, base = rng.randrange(4), rng.randrange(4, 8)
    kind = rng.randrange(20)
    if kind < 4:
        return [0x2000 | rng.choice((0, 2, 3)) << 11 | low << 8 | rng.randrange(256)]
    if kind < 6:
        return [0x1800 | rng.randrange(2) << 9 | rng.randrange(4) << 6 | rng.randrange(4) << 3 | low]
    if kind < 11:                                                   # STR, STRB, STRH
        # STR, STRB, STRH 명령
        return [rng.choice((0x6000, 0x7000, 0x8000, 0x8000)) | rng.randrange(32) << 6 | base << 3 | low]
    if kind < 13:                                                   # LDR, LDRH: pick up instructions as data
        # LDR, LDRH로 명령을 데이터처럼 읽는다.
        return [rng.choice((0x6800, 0x8800)) | rng.randrange(32) << 6 | base << 3 | low]
    if kind == 13:
        return [0xC000 | base << 8 | rng.randrange(1, 16)]          # STMIA over the code
            # STMIA로 코드 위에 쓴다.
    if kind == 14:
        return [0xE000 | rng.randrange(-20, 40) & 0x7FF]
    if kind == 15:
        return [0xD000 | rng.randrange(14) << 8 | rng.randrange(-20, 40) & 0xFF]
    if kind < 19:                                                   # BL, near and to other pages
        # 가까운 곳과 다른 페이지로 가는 BL
        offset = 2 * rng.randrange(-200, 200)
        return [0xF000 | offset >> 12 & 0x7FF, 0xF800 | offset >> 1 & 0x7FF]
    return [0x4770]


def fill(rng, size):
    halfwords = []
    while len(halfwords) < size // 2:
        halfwords += instruction(rng)
    return struct.pack(f"<{size // 2}H", *halfwords[:size // 2])


def twin(path, seed, ncores, options, schedule):
    rng, options = random.Random(seed), dict(options)
    split = options.pop('split', False)                             # the code area lies in two regions that share a page
        # 코드가 페이지 하나를 공유하는 두 영역에 걸쳐 있다.
    machine = common.Machine(ncores, schedule=schedule, seed=seed, **options)
    machine.map_rom(0, 0x1000)
    machine.map_ram(RAM, 0x184 if split else 0x2000)
    if split:
        machine.map_ram(RAM + 0x184, 0x1E7C)
    machine.load_elf(path)
    machine.reset()
    code = fill(rng, CODE_SIZE)
    for at, end in ((0, 0x184), (0x184, CODE_SIZE)):
        machine.write_bytes(RAM + at, code[at:end])
    for cpu in machine.cores:
        table = 0x400 + 0x200 * cpu.index                           # in ROM, written by the host
            # 호스트가 ROM에 쓴다.
        pointers = [RAM + 4 * rng.randrange(CODE_SIZE // 4 - 32) for _ in range(4)]
        machine.write_bytes(table, struct.pack("<4I", *pointers) + fill(rng, 256))
        cpu.regs[8], cpu.regs[9], cpu.regs[10] = rng.getrandbits(32), RAM + 0x2000 - 0x200 * cpu.index, table
        cpu.sp, cpu.pc = cpu.regs[9], RAM
        cpu.regs[4:8] = pointers
        if options:
            cpu._scs_write(0xE000ED94, 4, 5 if cpu.index % 2 else 0)        # MPU on some cores, default map for all else
                # 일부 코어는 MPU를 쓰고 나머지는 기본 맵을 쓴다.
            if cpu.index & 2 or ncores == 1:
                cpu.control = 1
    if options:                                                     # unprivileged code needs regions: everything open
        # 비특권 코드에는 영역이 필요해 모두 열어 둔다.
        for cpu in machine.cores:
            for number, (address, rasr) in enumerate(((0, 0x06000023), (RAM, 0x0300001F))):
                cpu._scs_write(0xE000ED9C, 4, address | 0x10 | number)
                cpu._scs_write(0xE000EDA0, 4, rasr)
    return machine


def compare(path, seed, ncores, options, schedule, steps, sabotage=None):
    """Run the cached and the uncached machine side by side; returns (steps done, difference or None, invalidations)."""
    cached, fresh = twin(path, seed, ncores, options, schedule), twin(path, seed, ncores, options, schedule)
    drops, invalidate = 0, sabotage(cached) if sabotage else cached.bus.code_written

    def counting(addr, size):
        nonlocal drops
        before = sum(map(len, (cache for cpu in cached.cores for cache in cpu._caches)))
        invalidate(addr, size)
        drops += before != sum(map(len, (cache for cpu in cached.cores for cache in cpu._caches)))
    cached.bus.code_written = counting

    def advance(machine, count, flush):
        try:
            if not flush:
                machine.run(count)
            else:
                for _ in range(count):
                    for cpu in machine.cores:
                        for cache in cpu._caches:
                            cache.clear()
                    machine.step()
            return None
        except common.EmuError as error:
            return error.reason
    while cached.steps < steps:
        ends = advance(cached, 8, False), advance(fresh, 8, True)
        states = [([common.core_state(cpu) for cpu in m.cores], [bytes(region.data) for region in m.bus.regions]) for m in (cached, fresh)]
        if ends[0] != ends[1] or states[0] != states[1]:
            return cached.steps, f"steps {cached.steps - 8}..{cached.steps}: {ends}, pc " \
                f"{[[hex(row[0][15]) for row in state[0]] for state in states]}", drops
        if ends[0]:
            break
    return cached.steps, None, drops


def test_random(out, quick):
    group = Group("self-modifying code, cached vs not")
    path = harness.assemble(out, "smc", FAULT_HANDLER, "SECTIONS { .text 0 : { *(.text) } }")
    steps, seeds, total, dropped = 1000 if quick else 4000, 24 if quick else 160, 0, 0
    configurations = [(1, {}, 'lockstep'), (3, {}, 'lockstep'), (1, {'mpu': True, 'unprivileged': True}, 'lockstep'),
                      (4, {'mpu': True, 'unprivileged': True}, 'lockstep'), (2, {}, 'cycles'), (3, {}, 'random'), (2, {'split': True}, 'lockstep')]
    for seed in range(seeds):
        ncores, options, schedule = configurations[seed % len(configurations)]
        done, difference, drops = compare(path, seed, ncores, options, schedule, steps)
        total, dropped = total + done, dropped + drops
        group.equal(difference, None, f"seed {seed}, {ncores} cores, {schedule}, {options}")
    group.note(f"{total} steps of self-modifying code, {dropped} writes that hit decoded instructions")

    def nothing(machine):
        return lambda addr, size: None

    def first_half_only(machine):                                   # a write to the second half of a BL is overlooked
        # BL의 뒷부분에 쓴 값을 놓친다.
        return lambda addr, size: [cache.pop(at, None) for cpu in machine.cores for cache in cpu._caches
                                   for at in range(addr & ~1, addr + size, 2)]

    def own_core_only(machine):
        return lambda addr, size: machine.cores[0]._forget(addr, addr + size)
    for sabotage in (nothing, first_half_only, own_core_only):
        for seed in range(400):
            ncores, options, schedule = configurations[seed % len(configurations)]
            if compare(path, seed, ncores, options, schedule, 4000, sabotage)[1]:
                break
        else:
            seed = None
        group.check(seed is not None, f"control: with broken invalidation ({sabotage.__name__}) the comparison has to fail")
        group.note(f"control: invalidation '{sabotage.__name__}' is caught by program {seed}")
    return group


def test_modules(out, quick):
    """Load, call, replace, call again: three modules at one address, copied by the host and by the guest."""
    group = Group("modules replaced in RAM")
    M = 0xFFFFFFFF

    def model(name, x):
        mul, add, rounds = {'a': (0x01000193, 0x1234567, 5), 'b': (33, 7, 9), 'c': (0x9E3779B1, 0x55, 3)}[name]
        for i in range(rounds):
            y = {'a': x + i, 'b': x ^ i, 'c': x - i}[name] & M
            x = (y ^ y >> 7) * mul + add & M
        return x
    path = common.compile_c(out, "modules", ["modules.c"], "modules.ld")
    for options in ({}, {'ncores': 3}):
        machine = common.Machine(**options)
        machine.map_rom(0, 0x4000)
        machine.map_ram(RAM, 0x2000)
        elf = machine.load_elf(path)
        machine.write32(4, elf.symbol("copy8"))
        machine.reset()
        rng, cores = random.Random(1), machine.cores
        for cpu in cores:
            cpu.sp = RAM + 0x2000 - 0x200 * cpu.index
        images = {name: machine.read_bytes(elf.symbol("mod_" + name), elf.symbol(f"mod_{name}_end") - elf.symbol("mod_" + name))
                  for name in 'abc'}
        wrong, count = [], 60 if quick else 600
        for turn in range(count):
            name, place = rng.choice('abc'), RAM + rng.choice((0x100, 0x1F0, 0x2FC, 0x400))
            how, writer = rng.choice(("host", "copy8", "copy16", "copy32", "ROM")), rng.choice(cores)
            if how == "ROM":
                place += 0x3000 - RAM                                   # the host programs ROM that has run already
                    # 호스트가 이미 실행한 ROM에 프로그램을 쓴다.
            if how in ("host", "ROM"):
                machine.write_bytes(place, images[name])
            else:
                writer.call(elf.symbol(how), place, elf.symbol("mod_" + name), len(images[name]))
            for cpu in cores:
                x = rng.getrandbits(32)
                if cpu.call(place, x) != model(name, x):
                    wrong.append((turn, name, how, hex(place), cpu.index))
        group.equal(wrong, [], f"{len(cores)} core(s): {count} times a module is copied over another one and called")
    return group


def test_exact_moment(out, quick):
    """Core 1 rewrites the second half of a BL that all cores execute: cores before it in the step still see the old one."""
    group = Group("BL rewritten by another core")
    target_a, target_b, at = RAM + 0x40, RAM + 0x80, RAM + 0x1FE         # the BL straddles two pages
        # BL이 두 페이지에 걸쳐 있다.
    half = lambda target: 0xF800 | target - at - 4 >> 1 & 0x7FF  # noqa: E731
    first = 0xF000 | target_a - at - 4 >> 12 & 0x7FF
    for schedule in ('lockstep', 'cycles'):
        for writer in range(3):
            machine = common.Machine(3, schedule=schedule)
            machine.map_rom(0, struct.pack("<2I", RAM + 0x1000, 0x101) + bytes(0xF8) + struct.pack("<2H", 0x8008, 0xE7FE))
            machine.map_ram(RAM, 0x1000)
            machine.write16(at, first)
            machine.write16(at + 2, half(target_a))
            for target in (target_a, target_b):                          # BX r7: back to the BL
                # BX r7로 BL에 돌아간다.
                machine.write_bytes(target, struct.pack("<H", 0x4738))
            machine.reset()
            trace = []
            machine.trace = lambda core, pc, text: trace.append((machine.steps, core, pc))
            for cpu in machine.cores:
                cpu.regs[7], cpu.pc = at + 1, at
            machine.run(24)                                              # everybody has executed the BL several times
                # 모든 코어가 BL을 여러 번 실행했다.
            cpu = machine.cores[writer]
            cpu.regs[0], cpu.regs[1], cpu.pc, cpu._busy = half(target_b), at + 2, 0x100, 0         # STRH r0, [r1]
                # STRH r0, [r1] 명령
            for other in machine.cores:                                  # all others are about to execute the BL
                # 나머지 코어는 모두 BL을 실행하기 직전이다.
                if other is not cpu:
                    other.pc, other._busy = at, 0
            start = len(trace)
            machine.run(8)
            jumps = {core: pc for step, core, pc in reversed(trace[start:]) if pc in (target_a, target_b)}
            want = {core: target_a if core < writer else target_b for core in range(3) if core != writer}
            group.equal({core: jumps.get(core) for core in want}, want, f"{schedule}: core {writer} writes; first call of the others")
    return group


def test_neighbours(out, quick):
    """Variables on the page of the running code, as when a loaded module's .data follows its .text: every store counts,
    and it costs no decoded instruction unless it hits one."""
    group = Group("data next to code")
    for padding in (0, 40, 100):
        # LDR r2, [r1]; ADDS r2, #1; STR r2, [r1]; some more instructions; BX lr: a function that counts its calls
        # 호출 횟수를 세는 함수다. LDR r2, [r1], ADDS r2, #1, STR r2, [r1]에 이어 명령 몇 개를 더 실행하고 BX lr로 돌아간다.
        function = struct.pack("<3H", 0x680A, 0x3201, 0x600A) + struct.pack("<H", 0x1C40) * padding + struct.pack("<H", 0x4770)
        for gap in (0, 4, 0x40, 0x800):
            machine = common.Machine(2)
            machine.map_rom(0, struct.pack("<2I", RAM + 0x1000, 0x101) + bytes(0x100))
            machine.map_ram(RAM, 0x1000)
            machine.reset()
            machine.write_bytes(RAM + 0x100, function)
            address = RAM + 0x100 + len(function) + gap
            for i in range(20):
                machine.cores[i % 2].call(RAM + 0x100, 0, address)
            group.equal(machine.read32(address), 20, f"{padding + 4} instructions, variable {gap} bytes behind them: counter")
            missing = [hex(at) for cpu in machine.cores for at in range(RAM + 0x100, RAM + 0x100 + len(function), 2) if at not in cpu._code]
            group.equal(missing, [], f"{padding + 4} instructions, variable {gap} bytes behind them: instructions to decode again")
    return group


def run(out, quick):
    return [test_random(out, quick), test_modules(out, quick), test_exact_moment(out, quick), test_neighbours(out, quick)]

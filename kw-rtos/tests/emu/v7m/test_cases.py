"""The case table on the simulator: every instruction from several states, each register, flag and byte compared.

A case that may stand in an IT block is run a second time behind an IT instruction with a condition that comes round.
"""
import os
import random

from . import cases, world
from .spec import CONDITIONS, DATA, DATA_SIZE, State

SLOT, FIRST = 8, 0x1000                             # bytes per case; where the cases start in ROM
                                                    # 사례당 바이트 수와 ROM에서 사례가 시작하는 위치
SCRIPT = """
SECTIONS {{ .text {first:#x} : {{ *(.text) }}  .sizes 0x10000000 : {{ *(.sizes) }} }}
"""


def slots_of(group, rng, quick):
    """(case, condition or None) in the order of the slots."""
    result = []
    for case in cases.GROUPS[group](rng, quick):
        result.append((case, None))
        if case.it and (not quick or rng.random() < 0.4):
            result.append((case, len(result) % 14))
    return result


def build(out, name, slots):
    """The ROM image of the slots.  Sizes come from the assembler, so that a wrong choice of the encoding is noticed."""
    lines = ['.syntax unified', '.thumb', '.text']
    for case, cond in slots:
        name_of = '' if cond is None else CONDITIONS[cond]
        lines += [f'.balign {SLOT}', f'it {name_of}' if name_of else '', f'1: {case.text(name_of)}', '2:',
                  '.pushsection .sizes, "a"', '.byte 2b - 1b', '.popsection']
    lines += ['.balign 8', '.space 1024, 0x5a']     # what the last literals and tables read
                                                    # 마지막 리터럴과 테이블에서 읽는 값
    elf = world.assemble(out, name, '\n'.join(lines) + '\n', SCRIPT.format(first=FIRST))
    return world.image(elf, '.text', os.path.join(out, name + '.bin')), world.image(elf, '.sizes', os.path.join(out, name + '.siz'))


def random_state(rng, code):
    registers = [cases.random_word(rng) for _ in range(13)] + [DATA + 4 * rng.randrange(DATA_SIZE // 4), cases.random_word(rng)]
    return State(registers, rng.getrandbits(5), bytearray(rng.randbytes(DATA_SIZE)), code, FIRST)


def differences(cpu, memory, state):
    """What the core shows that the state does not say."""
    found = [f"{cases.reg(i)} {cpu.regs[i]:#x}, expected {want:#x}" for i, want in enumerate(state.r) if cpu.regs[i] != want]
    if cpu.pc != state.next:
        found.append(f"pc {cpu.pc:#x}, expected {state.next:#x}")
    if cpu.xpsr & 0xFF00FFFF != state.xpsr:
        found.append(f"xpsr {cpu.xpsr:#010x}, expected {state.xpsr:#010x} (NZCVQ and IT)")
    if memory is not None and memory != state.mem:
        at = next(i for i in range(DATA_SIZE) if memory[i] != state.mem[i])
        found.append(f"memory at {DATA + at:#x}: {memory[at]:#x}, expected {state.mem[at]:#x}")
    return found


def run_group(group, name, out, quick, rng):
    slots = slots_of(name, rng, quick)
    file = name.replace(' ', '-')
    code, sizes = build(out, file, slots)
    m = world.machine()
    m.map_rom(world.ROM, len(code) + 0x2000)
    m.map_ram(world.RAM, world.RAM_SIZE)
    m.write_bytes(0, bytes(0x1000))
    m.write32(0, world.RAM + world.RAM_SIZE)
    m.write32(4, FIRST | 1)
    m.write_bytes(FIRST, code)
    m.reset()
    cpu = m.cores[0]
    for number, (case, cond) in enumerate(slots):
        if not group.check(sizes[number] == (case.size or sizes[number]), f"{case.text()}: {sizes[number]} bytes, not {case.size}"):
            continue
        for _ in range(2 if quick else 12):
            state = random_state(rng, code)
            if case.prepare:
                case.prepare(state, rng)
            cpu.regs = state.r + [FIRST + number * SLOT]
            cpu.xpsr = state.xpsr
            if case.memory:
                m.write_bytes(DATA, bytes(state.mem))
            before = list(state.r), state.flags
            state.addr = FIRST + number * SLOT
            if cond is not None:
                state.addr += 2
                state.it = cond << 4 | 8
            state.next = state.addr + sizes[number]
            if state.passes():
                case.apply(state, cond is not None)
            if cond is not None:
                state.it = 0
            try:
                m.step()
                if cond is not None:
                    m.step()
                wrong = differences(cpu, m.read_bytes(DATA, DATA_SIZE) if case.memory else None, state)
            except world.EmuError as error:
                wrong = [f"EmuError: {error.reason}"]
                m.reset()
            if not group.check(not wrong, ''):
                text = f"it {CONDITIONS[cond]}; {case.text(CONDITIONS[cond])}" if cond is not None else case.text()
                words = ' '.join(f"{value:x}" for value in before[0])
                group.messages[-1] = f"{text}: {'; '.join(wrong)} | r0-r14 {words} NZCVQ {before[1]:05b}"
                m.reset()                           # the core may be in a fault handler
                                                    # 코어가 결함 핸들러 안에 있을 수 있다.
                break
    group.note(f"{len(slots)} cases")


def run(out, quick, seed=1):
    groups = []
    for name in cases.GROUPS:
        group = world.harness.Group(f"v7m {name}")
        run_group(group, name, out, quick, random.Random(f"{name} {seed}"))
        groups.append(group)
    return groups

"""Random programs out of the case table: straight code, forward branches and IT blocks of every shape, up to the end in one run().

The case table looks at single steps from a fresh state; here a mistake that shows later shows as well - flags that are
computed late, a wrong length, an IT state that is not advanced.  Half of the programs are interrupted all the time by a
handler that destroys what a handler may destroy: nothing of that may be seen, not even in the middle of an IT block.
"""
import os
import random

from . import cases, world
from .spec import CONDITIONS, DATA, DATA_SIZE, State, condition
from .test_cases import FIRST, SCRIPT, differences, random_state

GROUPS = [name for name in cases.GROUPS if name not in ('branches', 'IT')]
STACK = world.RAM + 0x10000                         # of the interrupted programs, away from the data window
                                                    # 인터럽트가 발생한 프로그램용이다. 데이터 구간과 떨어져 있다.
PRELUDE = f"""
    .syntax unified
    .thumb
    .text
    .word {world.RAM + world.RAM_SIZE:#x}, start + 1
    .rept 62
    .word handler + 1
    .endr
start:                              @ the first two interrupts enabled, the second one more urgent
    ldr r0, =0xE000E100
    movs r1, #3
    str r1, [r0]
    ldr r0, =0xE000E400
    movs r1, #0x80
    strb r1, [r0]
    b .
    .balign 4
handler:                            @ destroys the registers and flags of the interrupted code that a handler may destroy
    mrs r3, ipsr
    cmp r3, #17
    itett ne
    movne r0, #0x5a
    mvneq r0, r3
    addne r1, r0, r3, lsl #7
    subsne r2, r1, #1
    msr apsr_nzcvq, r0
    movw r12, #0xdead
    clrex
    push {{r4, lr}}
    mov r4, r12
    pop {{r4, pc}}
    .ltorg
    .org {FIRST:#x}
"""


class Recorder(list):
    """Registers that remember which of them prepare() has set."""

    def __init__(self, values):
        super().__init__(values)
        self.written = set()

    def __setitem__(self, index, value):
        self.written.add(index)
        super().__setitem__(index, value)


class Program:
    """items: (text, effect, target).  The effect takes the state; `target` is the item that a branch goes to, or None."""

    def __init__(self, rng, pool, length, no_stack):
        self.rng, self.items = rng, []
        while len(self.items) < length:
            kind = rng.random()
            if kind < 0.35:
                self.block(pool, no_stack)
            elif kind < 0.45:
                self.skip(pool, no_stack)
            else:
                self.plain(self.pick(pool, no_stack))
        self.items.append(('b .', None, None))

    def pick(self, pool, no_stack, in_it=False, prepared=True):
        """A case that fits here, with the instructions that load the registers it wants."""
        while True:
            case = self.rng.choice(self.rng.choice(pool))
            text = case.text()
            if in_it and not case.it or 'msr msp' in text.replace('  ', ' ') or case.prepare and not prepared:
                continue
            if no_stack and ('sp' in text or case.name in ('push', 'pop', 'clrex')):
                continue
            if not case.prepare:
                return case, []
            state = State(Recorder(cases.random_word(self.rng) for _ in range(15)), 0, bytearray(DATA_SIZE))
            case.prepare(state, self.rng)
            if 13 in state.r.written or any(state.mem):
                continue
            return case, [(r, state.r[r]) for r in sorted(state.r.written)]

    def load(self, registers):
        for r, value in registers:
            self.items.append((f"movw {cases.reg(r)}, #{value & 0xFFFF}", lambda s, r=r, v=value: s.put(r, v & 0xFFFF), None))
            self.items.append((f"movt {cases.reg(r)}, #{value >> 16}", lambda s, r=r, v=value: s.put(r, v), None))

    def plain(self, chosen):
        case, registers = chosen
        self.load(registers)
        self.items.append((case.text(), lambda s: case.apply(s), None))

    def block(self, pool, no_stack):
        """IT with one to four instructions, T and E in any order.  Only the first may need registers of its own."""
        code, others = self.rng.randrange(14), self.rng.randrange(4)
        chosen = [self.pick(pool, no_stack, True, i == 0) for i in range(others + 1)]
        self.load(chosen[0][1])
        same = [True] + [self.rng.random() < 0.6 for _ in range(others)]
        mask = 0
        for taken in same[1:]:
            mask = mask << 1 | (code & 1 if taken else code & 1 ^ 1)
        mask = (mask << 1 | 1) << (3 - others)

        def enter(s):
            s.it = code << 4 | mask
        self.items.append((f"it{''.join('t' if t else 'e' for t in same[1:])} {CONDITIONS[code]}", enter, None))
        for (case, _), taken in zip(chosen, same):
            self.items.append((case.text(CONDITIONS[code if taken else code ^ 1]), lambda s, c=case: c.apply(s, True), None))

    def skip(self, pool, no_stack):
        """A conditional branch forward over a few instructions."""
        code, at = self.rng.randrange(14), len(self.items)
        self.items.append(None)
        for _ in range(self.rng.randrange(1, 4)):
            self.plain(self.pick(pool, no_stack))
        def leap(s):
            if condition(code, s):
                s.next = None                       # walk() goes to the target
                                                    # walk()가 목적지로 간다.
        self.items[at] = (f"b{CONDITIONS[code]}.{self.rng.choice('nw')}", leap, len(self.items))


def source(programs):
    lines = [PRELUDE]
    for number, program in enumerate(programs):
        lines.append('.balign 4')
        for index, (text, _, target) in enumerate(program.items):
            label = f"L{number}_{index}"
            lines += [f"{label}: {text}{f' L{number}_{target}' if target else ''}",
                      '.pushsection .sizes, "a"', f'.word {label}', '.popsection']
    return '\n'.join(lines + ['.space 5000, 0xa5', ''])     # literal loads read beyond the last program
                                                            # 리터럴 읽기가 마지막 프로그램 뒤까지 이어진다.


def walk(program, addresses, state):
    """Changes the state by one instruction after the other as the manual says; yields the text of each when it is done."""
    index = 0
    while program.items[index][1]:
        text, effect, target = program.items[index]
        state.addr, state.next = addresses[index], addresses[index + 1]
        if text.startswith('it'):
            effect(state)
        else:
            if state.passes():
                effect(state)
            state.advance()
        index = target if state.next is None else index + 1
        state.next = addresses[index]
        yield text


def copy(state):
    return State(list(state.r), state.flags, bytearray(state.mem), state.rom, state.rom_base)


def locate(m, program, addresses, state):
    """Runs the program again step by step to name the first instruction with a wrong effect."""
    before = copy(state)
    for text in walk(program, addresses, state):
        m.step()
        wrong = differences(m.cores[0], m.read_bytes(DATA, DATA_SIZE), state)
        if wrong:
            return f"{text}: {'; '.join(wrong)} | before: {' '.join(f'{r:x}' for r in before.r)} {before.flags:05b}"
        before = copy(state)
    return "no instruction is wrong step by step"


def start(m, state, address):
    cpu = m.cores[0]
    cpu.regs = state.r + [address]
    cpu.xpsr = state.xpsr
    m.write_bytes(DATA, bytes(state.mem))


def run(out, quick, seed=1):
    group = world.harness.Group("v7m random programs")
    rng = random.Random(f"programs {seed}")
    pool = [[case for case in cases.GROUPS[name](rng, True)] for name in GROUPS]
    count, length = (60, 60) if quick else (1000, 80)
    programs = [Program(rng, pool, length, bool(number % 2)) for number in range(count)]
    os.makedirs(out, exist_ok=True)
    elf = world.assemble(out, 'programs', source(programs), SCRIPT.format(first=0))
    code = world.image(elf, '.text', os.path.join(out, 'programs.bin'))
    raw = world.image(elf, '.sizes', os.path.join(out, 'programs.siz'))
    labels = iter([int.from_bytes(raw[i:i + 4], 'little') & ~1 for i in range(0, len(raw), 4)])
    m = world.machine()
    m.map_rom(world.ROM, len(code) + 0x100)
    m.map_ram(world.RAM, world.RAM_SIZE)
    m.write_bytes(0, code)
    total = interrupts = 0

    def restart(schedule):
        m.set_schedule(schedule)
        m.reset()
        m.run(100)                                  # the start code; it ends in a loop
                                                    # 시작 코드는 루프로 끝난다.
    restart('lockstep')
    schedule = 'lockstep'
    for number, program in enumerate(programs):
        addresses = [next(labels) for _ in program.items]
        for turn in range(1 if quick else 3):
            wanted = ('lockstep', 'cycles', 'random')[number // 2 % 3]
            if wanted != schedule:
                schedule = wanted
                restart(schedule)
            state = random_state(rng, code)
            state.rom_base = 0
            if number % 2:
                state.r[13] = STACK
            begin = copy(state)
            steps = sum(1 for _ in walk(program, addresses, state))
            total += steps
            start(m, begin, addresses[0])
            if number % 2:
                cpu, at = m.cores[0], m.steps + 1
                for _ in range(steps * 2):
                    at += rng.randrange(1, 14)
                    m.at(at, lambda irq=rng.randrange(2): cpu.set_pending(irq))
                    interrupts += 1
            try:
                reason = m.run(steps * 60 + 1000, until=addresses[-1])
                if number % 2:                      # let the events that are left over pass
                                                    # 남은 이벤트를 흘려보낸다.
                    ahead = at - m.steps + 60
                    if ahead > 0:
                        m.run(ahead)
                    m.run(200, until=addresses[-1])
                wrong = differences(m.cores[0], m.read_bytes(DATA, DATA_SIZE), state)
                if reason != 'until':
                    wrong = [f"the run ended with {reason}"] + wrong[:3]
            except world.EmuError as error:
                wrong = [f"EmuError: {error.reason}"]
            if not group.check(not wrong, ''):
                message = f"program {number} ({schedule}, {'interrupted' if number % 2 else 'alone'}): {'; '.join(wrong[:4])}"
                try:
                    restart(schedule)
                    start(m, begin, addresses[0])
                    message += f" | first: {locate(m, program, addresses, begin)}"
                except world.EmuError as error:
                    message += f" | step by step: EmuError {error.reason}"
                group.messages[-1] = message
                restart(schedule)
                break
    group.note(f"{count} programs, {total} instructions, {interrupts} interrupts")
    return [group]

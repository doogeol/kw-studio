"""Every 16-bit encoding and many 32-bit ones: which are instructions, which are a UsageFault, and which kind of it.

What the instruction does is the matter of the case table; here it only must not be taken for something undefined, and
the undefined ones - the DSP, saturating and SIMD instructions of a Cortex-M4 among them - must not do anything.
"""
import os
import random
import re

from . import encodings, world
from .encodings import NO_COPROCESSOR, UNDEFINED, VALID

CODE, AREA, PARK, MAILBOX = 0x1000, 0x20010000, 0x20018000, 0x20000000
FIRMWARE = f"""
    .syntax unified
    .thumb
    .section .vectors, "a"
    .word 0x20020000, setup + 1
    .rept 62
    .word fault + 1
    .endr
    .text
setup:                              @ MemManage, BusFault and UsageFault enabled
    ldr r0, =0xE000ED24
    ldr r1, =0x00070000
    str r1, [r0]
    b 1f                            @ no branch to park: ld 2.45 refuses one to a global label of unknown kind
fault:                              @ report the cause and continue at park, whatever the code was
    ldr r0, =0xE000ED28
    ldr r1, [r0]
    str r1, [r0]
    ldr r0, ={MAILBOX:#x}
    mrs r2, ipsr
    stmia r0!, {{r1, r2}}
    ldr r1, =park
    str r1, [sp, #24]
    ldr r1, =0x01000000
    str r1, [sp, #28]
    bx lr
    .global park
park:
1:  b 1b
"""


def machine(out):
    m = world.machine()
    m.map_rom(world.ROM, 0x100000)
    m.map_ram(world.RAM, world.RAM_SIZE)
    elf = m.load_elf(world.assemble(out, 'encodings', FIRMWARE))
    m.reset()
    park = elf.symbol('park') & ~1
    assert m.run(1000, until=park) == 'until'
    return m, park


def judge(m, park, address, group, code, want):
    """Executes the instruction at `address` once and compares what became of it."""
    cpu = m.cores[0]
    cpu.regs = [AREA + 0x100 * i for i in range(8)] + [4 * i for i in range(8, 13)] + [0x20020000 - 256, PARK | 1, address]
    cpu.xpsr = 0x01000000
    m.write32(MAILBOX, 0)
    m.write32(MAILBOX + 4, 0)
    try:
        m.step()
        if cpu.xpsr & 0x1FF:
            m.run(100, until=park)
        cause, number = m.read32(MAILBOX), m.read32(MAILBOX + 4)
        got = UNDEFINED if cause >> 16 & 1 else NO_COPROCESSOR if cause >> 19 & 1 else VALID
        text = f"{got} (exception {number}, CFSR {cause:#x})"
    except world.EmuError as error:
        got = text = error.reason
        if 'device memory' in got:                  # a valid load that went to the wrong place: UNPREDICTABLE there
                                                    # 유효한 읽기 명령이 잘못된 위치로 갔다. 그곳에서는 UNPREDICTABLE이다.
            got = VALID
        m.reset()
        m.run(1000, until=park)
    group.check(got == want, f"{code}: {text}, expected {want}")


def narrow(group, out, quick, rng):
    m, park = machine(out)
    codes = [code for code in range(0xE800) if encodings.classify16(code)]
    if quick:
        codes = [code for code in codes if code >> 12 in (4, 11, 13) and rng.random() < 0.2 or rng.random() < 0.02]
    m.write_bytes(CODE, b''.join(code.to_bytes(2, 'little') + b'\x00\xbf' for code in codes))
    for i, code in enumerate(codes):
        judge(m, park, CODE + 4 * i, group, f"{code:04x}", encodings.classify16(code))
    group.note(f"{len(codes)} encodings")


def random_halfword(rng):
    """Random nibbles in which 0 and 15 are frequent: they select most of the special forms."""
    return sum(rng.choice((0, 15, rng.randrange(16), rng.randrange(16))) << shift for shift in (0, 4, 8, 12))


def wide(group, out, quick, rng):
    m, park = machine(out)
    chosen = []
    counts = dict.fromkeys((VALID, UNDEFINED, NO_COPROCESSOR), 0)
    for high in range(0xE80, 0x1000):               # every value of the bits above the first register field
                                                    # 첫 레지스터 필드 위쪽 비트의 모든 값
        for _ in range(6 if quick else 60):
            first = high << 4 | rng.choice((15, rng.randrange(16), rng.randrange(16), rng.randrange(16)))
            second = random_halfword(rng)
            want = encodings.classify32(first, second)
            if want:
                chosen.append((first, second, want))
                counts[want] += 1
    m.write_bytes(CODE, b''.join(a.to_bytes(2, 'little') + b.to_bytes(2, 'little') + b'\x00\xbf\x00\xbf' for a, b, _ in chosen))
    for i, (first, second, want) in enumerate(chosen):
        judge(m, park, CODE + 8 * i, group, f"{first:04x} {second:04x}", want)
    group.note(', '.join(f"{count} {name}" for name, count in counts.items()))


def disassembled(out, words):
    """GNU objdump's opinion on 32-bit encodings: the text per encoding."""
    path = os.path.join(out, 'words')
    source = '.thumb\n.syntax unified\n' + ''.join(f'.inst.w {first << 16 | second:#x}\n' for first, second in words)
    with open(path + '.S', 'w') as file:
        file.write(source)
    world.tool('arm-none-eabi-as', '-mcpu=cortex-m3', '-o', path + '.o', path + '.S')
    listing = world.tool('arm-none-eabi-objdump', '-d', path + '.o').decode()
    return [match[1] for match in re.finditer(r'^ *[0-9a-f]+:\t[0-9a-f ]+\t(.*)$', listing, re.M)]


def run(out, quick, seed=1):
    groups = []
    for name, test in ('16-bit', narrow), ('32-bit', wide):
        group = world.harness.Group(f"v7m {name} encodings")
        os.makedirs(out, exist_ok=True)
        test(group, out, quick, random.Random(f"{name} {seed}"))
        groups.append(group)
    return groups

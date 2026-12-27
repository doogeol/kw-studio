"""Random MPU set-ups against the access check of the manual (DDI 0419E, B3.5.1 and B2.3.3).

Regions 0-5 are random.  Region 7 is the test code in ROM and region 6 the stack, so that the probes and the
HardFault handler always work.  Every probe is an LDR, STR, LDM, STM or BX, privileged or not, at an address near
the edges of the regions and subregions; the HardFault handler reports a refused access in r7.
"""
import random

from .support import Checks, Rig, assemble, program

STACK, BLOCK = 0x20030000, 0x10000
BLOCKS = (0x20000000, 0x48000000, 0x60000000, 0x9FFF0000, 0xA0000000, 0xC0000000, 0xE0100000, 0xFFFF0000)
MPU_CTRL, MPU_RNR, MPU_RBAR, MPU_RASR = 0xE000ED94, 0xE000ED98, 0xE000ED9C, 0xE000EDA0
BX_LR = 0x4770

SOURCE = program("""
reset:
    b .
poke:
    str r1, [r0]
    bx lr
peek:
    ldr r0, [r0]
    bx lr
jump:
    bx r0
peek2:
    ldmia r0!, {r2, r3}
    bx lr
poke2:
    mov r2, r1
    stmia r0!, {r1, r2}
    bx lr
hardfault:
    movs r7, #1                     @ refused: go on at the stacked LR
    ldr r0, [sp, #20]
    subs r0, #1
    str r0, [sp, #24]
    bx lr
""", {'hardfault'})


def allowed(addr, kind, privileged, ctrl, regions):
    """ValidateAddress() and CheckPermission(); kind is 'r', 'w' or 'x', regions maps number -> (rbar, rasr)."""
    space = addr >> 29
    ap, xn, hit = 3, space in (2, 5, 6, 7), False
    if not ctrl & 1:
        hit = True
    else:
        hit = bool(ctrl & 4) and privileged                               # PRIVDEFENA
            # PRIVDEFENA 비트
        for number in range(8):                                           # the highest matching region wins
            # 일치하는 영역 중 번호가 가장 큰 영역이 우선한다.
            rbar, rasr = regions.get(number, (0, 0))
            if rasr & 1:
                lsbit = (rasr >> 1 & 31) + 1
                if lsbit == 32 or addr >> lsbit == rbar >> lsbit:
                    subregion = addr >> (lsbit - 3) & 7
                    if not rasr >> (8 + subregion) & 1:
                        ap, xn, hit = rasr >> 24 & 7, bool(rasr >> 28 & 1), True
    xn = xn or space == 7                                                 # system space is execute never
        # 시스템 공간에서는 실행을 금지한다.
    if not hit:
        return False
    write = kind == 'w'
    fault = {0: True, 1: not privileged, 2: not privileged and write, 3: False,
             5: not privileged or write, 6: write, 7: write}[ap]
    return not fault and not (kind == 'x' and xn)


def random_region(rng):
    """(rbar, rasr) of a region around one of the RAM blocks."""
    size = rng.choice((7, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 28, 29, 31))
    target = rng.choice(BLOCKS) + rng.randrange(BLOCK)
    base = target >> size + 1 << size + 1 & 0xFFFFFFFF
    srd = rng.choice((0, 0, rng.getrandbits(8), 1 << rng.randrange(8)))
    attributes = rng.getrandbits(3) << 16                                 # S, C, B
        # S, C, B 비트
    return base, rng.getrandbits(1) << 28 | rng.choice((0, 1, 2, 3, 5, 6, 7)) << 24 | attributes | srd << 8 | size << 1 | \
        (rng.random() < 0.85)


def probes(rng, regions):
    """Word addresses in the RAM blocks: some at random, some next to the edges of regions and subregions."""
    edges = []
    for rbar, rasr in regions.values():
        step = 1 << (rasr >> 1 & 31) - 2                                  # size of a subregion
            # 하위 영역의 크기
        edges += [rbar + rng.randrange(9) * step + rng.choice((-4, 0)) for _ in range(6)]
    found = [addr for addr in edges if any(base <= addr < base + BLOCK for base in BLOCKS)]
    return found + [rng.choice(BLOCKS) + rng.randrange(0, BLOCK, 4) for _ in range(12)]


def run(out, quick):
    checks, count = Checks("random MPU set-ups vs model"), 150 if quick else 900
    path = assemble(out, "mpu_random", SOURCE)
    rig = Rig(path, mpu=True, unprivileged=True, extra_ram=[(base, BLOCK) for base in BLOCKS[1:]])
    machine, cpu = rig.machine, rig.cpu
    for base in BLOCKS:
        machine.write_bytes(base, BX_LR.to_bytes(2, 'little') * (BLOCK // 2))
    poke = rig.sym('poke')
    functions = {'r': rig.sym('peek'), 'w': poke, 'x': rig.sym('jump'), 'rr': rig.sym('peek2'), 'ww': rig.sym('poke2')}
    total = refused = 0
    for seed in range(count):
        rng = random.Random(seed)
        regions = {number: random_region(rng) for number in range(6) if rng.random() < 0.7}
        regions[6] = STACK, 0x03000000 | 11 << 1 | 1                      # 4 KiB, full access
            # 4 KiB이며 모든 접근을 허용한다.
        regions[7] = 0, 0x06000000 | 11 << 1 | 1                          # 4 KiB of ROM, read-only
            # 읽기 전용 ROM 4 KiB
        ctrl = rng.choice((1, 3, 5, 5, 7, 7, 0, 4))
        cpu.control = 0
        cpu.call(poke, MPU_CTRL, 0, sp=STACK + 0x800)
        for number in range(8):
            rbar, rasr = regions.get(number, (0, 0))
            if rng.random() < 0.5:
                cpu.call(poke, MPU_RBAR, rbar | 0x10 | number, sp=STACK + 0x800)
            else:
                cpu.call(poke, MPU_RNR, number, sp=STACK + 0x800)
                cpu.call(poke, MPU_RBAR, rbar | rng.randrange(16), sp=STACK + 0x800)
            cpu.call(poke, MPU_RASR, rasr, sp=STACK + 0x800)
        cpu.call(poke, MPU_CTRL, ctrl, sp=STACK + 0x800)
        wrong = []
        for addr in probes(rng, regions):
            if STACK <= addr < STACK + 0x1000:
                continue
            for privileged in (True, False):
                for kind, function in functions.items():
                    if len(kind) > 1 and (addr + 4) % BLOCK == 0:         # the second word of LDM, STM is in the block, too
                        # LDM, STM의 두 번째 워드도 블록 안에 있다.
                        continue
                    cpu.control, cpu.regs[7] = 0 if privileged else 1, 0
                    cpu.call(function, addr + (kind == 'x'), BX_LR * 0x10001, sp=STACK + 0x800)
                    got = not cpu.regs[7]
                    want = all(allowed(addr + 4 * i, access, privileged, ctrl, regions) for i, access in enumerate(kind))
                    total += 1
                    refused += not want
                    if got != want:
                        wrong.append(f"{kind} at {addr:#010x}, {'' if privileged else 'un'}privileged: allowed = {got}")
        setup = {number: f"{rbar:08x}/{rasr:08x}" for number, (rbar, rasr) in regions.items()}
        checks.check(not wrong, f"mpu-random-{seed}", f"MPU_CTRL = {ctrl}, regions {setup}: {wrong[:4]}")
    checks.note(f"{count} set-ups, {total} accesses, {refused} refused")
    return [checks]

"""Every instruction encoding in many machine states, one instruction at a time, against the reference interpreter.

All 59392 16-bit encodings run from an address that is 0 and from one that is 2 mod 4; of the 32-bit space every first
halfword is covered, and MSR, MRS, the barriers and BL more densely.  The states mix operand boundaries, good and bad
pointers, device addresses and EXC_RETURN values, in privileged and unprivileged thread mode on either stack and in the
SVCall, NMI and nested handlers.  Compared are all registers, the flags, both stacks, the special registers, the event
register, all of RAM, and the order, size and value of every device access.
"""
import random
import struct

from .refmodel import ImplementationDefined
from .world import RAM, RAM_SIZE, SETUP, SETUP_SIZE, Core, Outside, Report, World, any_value, boundary, outcome

HANDLERS, CODE, SLOT = 0x100, 0x1000, 8
MODES = ('thread', 'thread', 'thread psp', 'thread unprivileged', 'svcall', 'svcall', 'nmi', 'nested')
SYSM = (0, 1, 2, 3, 5, 6, 7, 8, 9, 16, 20)


def rom_with(code):
    """Vector table with a NOP; B . handler for each exception, and the code."""
    vectors = [SETUP + SETUP_SIZE] + [HANDLERS + 4 * i | 1 for i in range(1, 48)]
    rom = bytearray(struct.pack('<48I', *vectors).ljust(HANDLERS, b'\0') + struct.pack('<HH', 0xBF00, 0xE7FE) * 48)
    return rom.ljust(CODE, b'\xff') + code


def random_state(rng, world, mode):
    core = world.core = Core(world.memory, world.core.extension)
    core.r = [any_value(rng) for _ in range(13)]
    core.SP_main = RAM + 4 * rng.randrange(RAM_SIZE // 4 + 1) if rng.random() < 0.9 else any_value(rng) & ~3
    core.SP_process = RAM + 4 * rng.randrange(RAM_SIZE // 4 + 1) if rng.random() < 0.9 else any_value(rng) & ~3
    core.LR = any_value(rng)
    core.N, core.Z, core.C, core.V, core.event = (rng.getrandbits(1) for _ in range(5))
    core.PRIMASK = int(rng.random() < 0.2)
    core.active = {'svcall': {11}, 'nmi': {2}, 'nested': {11, 2}}.get(mode, set())
    core.IPSR = min(core.active, default=0)
    core.SPSEL = int(mode == 'thread psp' or mode == 'thread unprivileged' and rng.random() < 0.5)
    core.nPRIV = int(core.extension and (mode == 'thread unprivileged' or rng.random() < 0.2))


def random_ram(rng):
    """Words that can also serve as exception frames and as return addresses."""
    words = []
    for i in range(RAM_SIZE // 4):
        if rng.random() < 0.3:                    # plausible xPSR values
                                                  # 가능한 xPSR 값
            words.append(rng.getrandbits(4) << 28 | (rng.random() < 0.9) << 24 | rng.getrandbits(1) << 9 |
                         rng.choice((0, 0, 0, 0, 11, 2)))
        elif rng.random() < 0.3:
            words.append(0x200 + 2 * rng.randrange(0x400))
        else:
            words.append(any_value(rng))
    return struct.pack(f'<{len(words)}I', *words)


def one_step(world, report, label):
    """Execute the instruction at the PC in both models, with the work at the following boundary, and compare."""
    core, cpu, machine = world.core, world.cpu, world.machine
    before = f"{label} at {core.PC:#x}, IPSR {core.IPSR}, CONTROL {core.SPSEL * 2 + core.nPRIV}, PRIMASK {core.PRIMASK}"

    def reference():
        core.step()
        core.boundary()

    def simulator():
        machine.step()
        boundary(cpu)
    try:
        want, why = outcome(reference)
    except (Outside, ImplementationDefined):
        return True
    got, reason = outcome(simulator)
    report.checks += 1
    if got != want:
        happened = got if got != 'ok' else f"HardFault ({cpu.fault_reason})" if cpu.fault_reason else 'carries on'
        report.mismatch(f"{why or core.name}: manual says {want}, simulator: {happened}", f"{before}: {reason or cpu.fault_reason}")
    elif got == 'ok':
        wrong = world.differences()
        if wrong:
            text = ', '.join(f"{k} = {v[0]:#x}, expected {v[1]:#x}" if isinstance(v[0], int) and isinstance(v[1], int)
                             else f"{k}: {v[0]}, expected {v[1]}" for k, v in wrong.items())
            report.mismatch(f"{core.name}: wrong {', '.join('memory' if k[0] == '[' else k for k in wrong)}", f"{before}: {text}")
        else:
            return True
    return False


def run_encodings(report, codes, states, seed, modes=MODES):
    """codes: tuples of halfwords.  Each is executed 'states' times, in turn at an address 0 and 2 mod 4 and without and
    with the Unprivileged/Privileged Extension."""
    rng = random.Random(seed)
    image = b''.join(struct.pack(f'<{len(code)}H', *code).ljust(SLOT, b'\0') for code in codes)
    worlds = [World(rom_with(shift + image), unprivileged=extension) for extension in (False, True) for shift in (b'', b'\0\0')]
    for world in worlds:
        world.fill(random_ram(rng))
    for i, code in enumerate(codes):
        for state in range(states):
            variant = (i + state) % 4
            world = worlds[variant]
            random_state(rng, world, rng.choice(modes))
            world.core.PC = CODE + SLOT * i + 2 * (variant % 2)
            world.load(world.core)
            if not one_step(world, report, ' '.join(f"{hw:04x}" for hw in code)) or rng.random() < 0.02:
                world.fill(random_ram(rng))                               # also makes both sides equal again
                    # 양쪽을 다시 같게 만들기도 한다.


def run(out, quick, seed=1):
    scale = 1 if quick else 4
    rng = random.Random(seed)
    reports = [Report("16-bit encodings, all of them"), Report("BX and POP {pc}: branches and exception returns"),
               Report("BL"), Report("MSR, MRS, CPS, SVC, hints"), Report("32-bit space, barriers, should-be bits")]
    run_encodings(reports[0], [(hw,) for hw in range(0xE800)], 2 * scale, seed)
    returns = [(0x4700 | m << 3,) for m in range(15)] * 20 + [(0xBD00 | n,) for n in range(256)] * 2 + [(0x4770,)] * 300
    run_encodings(reports[1], returns, 25 * scale, seed + 1, ('thread', 'thread psp', 'svcall', 'svcall', 'nmi', 'nested'))
    bl = [(0xF000 | rng.getrandbits(11), 0xD000 | rng.getrandbits(12) | rng.getrandbits(1) << 13) for _ in range(3000)]
    run_encodings(reports[2], bl, 2 * scale, seed + 2)
    system = [(0xF380 | n, 0x8800 | s) for s in range(256) for n in range(16) if s in SYSM or n < 2]
    system += [(0xF3EF, 0x8000 | d << 8 | s) for s in range(256) for d in range(16) if s in SYSM or d < 2]
    system += [(0xB662,), (0xB672,), (0xDF00,), (0xDF7F,), *((0xBF00 | h << 4,) for h in range(16))] * 20
    run_encodings(reports[3], system, 6 * scale, seed + 3)
    wide = [(hw, rng.getrandbits(16)) for hw in range(0xE800, 0x10000)]
    wide += [(0xF3B0 | rng.choice((15, 15, 15, rng.getrandbits(4))), 0x8000 | rng.choice((15, 15, 15, rng.getrandbits(4))) << 8 |
              rng.getrandbits(8) | (rng.random() < 0.1) << 13) for _ in range(2000)]
    wide += [(rng.choice((0xF380, 0xF390, 0xF3E0, 0xF3F0)) | rng.getrandbits(4), 0x8000 | rng.getrandbits(14) & 0x2FFF)
             for _ in range(2000)]
    run_encodings(reports[4], wide, scale, seed + 4)
    return reports

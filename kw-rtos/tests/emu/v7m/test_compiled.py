"""C programs compiled for the Cortex-M3 at five levels of optimisation, their output compared with that of the host.

The host builds of a random program at -O0 and -O2 have to agree first: that keeps undefined behaviour out of the oracle.
Some runs are disturbed by interrupts all the time, some use the schedule that counts cycles.
"""
import glob
import os
import random

from . import cgen, world
from .world import harness

LEVELS = ('-O0', '-O1', '-Os', '-O2', '-O3')
CRT = os.path.join(world.HERE, 'crt')
PER_FILE, MAX_STEPS = 15, 60_000_000


def build(out, name, source, level, defines=()):
    elf = os.path.join(out, f"{name}{level}.elf")
    world.tool(harness.ARM_CC, *world.FLAGS, *harness.C_FLAGS, '-Wno-unused', level, '-ffreestanding', '-nostdlib', *defines,
               f"-Wl,-T,{os.path.join(harness.CRT, 'link.ld')}", '-o', elf, os.path.join(CRT, 'start.S'),
               os.path.join(harness.CRT, 'out.c'), source, '-lgcc')
    return elf


def execute(elf, interrupts=0, schedule='lockstep'):
    """(output, exit code, why it ended, instructions).  `interrupts`: one every so many steps."""
    m = world.machine(schedule=schedule)
    m.map_rom(harness.ROM_BASE, harness.ROM_SIZE)
    m.map_ram(harness.RAM_BASE, harness.RAM_SIZE, 0xA5)
    console = world.devices.Console(harness.CONSOLE).attach(m)
    m.load_elf(elf)
    m.reset()
    if interrupts:
        def pend():
            m.cores[0].set_pending(m.steps % 32)
            m.at(m.steps + interrupts, pend)
        m.at(500, pend)
    try:
        reason = m.run(MAX_STEPS)
    except world.EmuError as error:
        reason = f"EmuError {error.reason}"
    return bytes(console.data), m.exit_code, reason, m.cores[0].steps


def compare(group, what, elf, want, status, **options):
    output, code, reason, steps = execute(elf, **options)
    if reason != 'exit':
        group.check(False, f"{what}: ended with {reason} after {steps} instructions, last output {output[-40:]!r}")
    elif output != want:
        group.check(False, f"{what}: {harness.first_difference(output, want)}")
    else:
        group.equal(code & 0xFF, status, f"{what}: exit status")
    return steps


def programs(group, out, quick):
    total, defines = 0, ('-DQUICK=1',) if quick else ()
    for source in sorted(glob.glob(os.path.join(world.HERE, 'ctests', '*.c'))):
        name = os.path.splitext(os.path.basename(source))[0]
        want, status = harness.run_host(harness.build_host(out, name, source, '-O1', defines))
        group.check(want, f"{name}: the host prints something")
        for level in LEVELS:
            elf = build(out, name, source, level, defines)
            total += compare(group, f"{name} {level}", elf, want, status)
            if level in ('-Os', '-O2') and not quick or level == '-O3':
                total += compare(group, f"{name} {level} with interrupts", elf, want, status, interrupts=37)
            if level == '-Os':
                total += compare(group, f"{name} {level} with cycles", elf, want, status, schedule='cycles')
    group.note(f"{total / 1e6:.1f} M instructions")


def random_functions(group, out, quick, seed):
    total, files = 0, 2 if quick else 36
    for number in range(files):
        rng, name = random.Random(f"c {seed} {number}"), f"random_{seed}_{number}"
        text, names = cgen.generate(rng, number * PER_FILE, PER_FILE)
        source = harness.write_if_changed(os.path.join(out, name + '.c'), text)
        plain, status = harness.run_host(harness.build_host(out, name, source, '-O0'))
        optimised, _ = harness.run_host(harness.build_host(out, name, source, '-O2'))
        if not group.check(plain == optimised and plain.count(b'\n') == len(names), f"{name}: the host builds agree"):
            continue
        for level in LEVELS:
            elf = build(out, name, source, level)
            options = {'interrupts': 41} if (number + LEVELS.index(level)) % 4 == 0 else {}
            output, _, reason, steps = execute(elf, **options)
            total += steps
            got, want = output.split(b'\n'), plain.split(b'\n')
            group.check(reason == 'exit', f"{name} {level}: ended with {reason} after {steps} instructions")
            for i, function in enumerate(names):
                group.check(got[i:i + 1] == want[i:i + 1], f"{name} {level} {options}: {function} gives {got[i:i + 1]}, host {want[i]}")
    group.note(f"{files * PER_FILE} functions, seed {seed}, {total / 1e6:.1f} M instructions")


def run(out, quick, seed=1):
    os.makedirs(out, exist_ok=True)
    fixed, generated = harness.Group("v7m C programs vs host"), harness.Group("v7m random C functions vs host")
    programs(fixed, out, quick)
    random_functions(generated, out, quick, seed)
    return [fixed, generated]

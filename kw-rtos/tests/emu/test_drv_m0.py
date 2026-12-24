#!/usr/bin/env python3
"""The driver core as real Cortex-M0 machine code: tests/emu/drv/core_m0.c on scripts/kwemu, with the C models of
tests/models as its hardware (kwsim.py).

  test_drv_m0.py [--out DIR]

Builds the devicetree of board emu_m0 with the overlay drv/drv_m0.overlay.dts, the program and the shared library of
the models, then runs the program twice: with the hardware as the devicetree describes it, where it has to end with
exit code 0 and without a violation, and once with the device wired to another interrupt line. That is the negative
control: no completion reaches the handler, so the program has to end with the line of the check that saw it.

Exit status: 0 good, 1 bad, 77 a compiler is missing."""
import argparse
import os
import re
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path[:0] = [os.path.join(ROOT, 'scripts'), os.path.join(ROOT, 'tests', 'devicetree'), HERE]
import dt_run                                                                   # noqa: E402
from kwemu import Machine, devices                                              # noqa: E402
from kwsim import KwSim                                                         # noqa: E402

ARM_CC = 'arm-none-eabi-gcc'
WARN = '-std=c11 -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wundef'.split()
CPU = '-mcpu=cortex-m0 -mthumb -Os -ffreestanding -ffunction-sections -fdata-sections -nostdlib'.split()
CONSOLE, TIME, REQUEST_LINE = 0x40000000, 0x40002000, 12        # as in drv/core_m0.c
MAX_STEPS = 5_000_000                                           # the program needs about 150,000


def path(*parts):
    return os.path.join(ROOT, *parts)


def build(out, host_cc):
    """Returns the ELF file, the library of the models and the numbers of the devicetree: {KW_DT_<name>: value}."""
    bindings = path('tests', 'drivers', 'core', 'bindings')
    dt_run.generate(out, [path('boards', 'emu_m0', 'board.dts'), path('tests', 'emu', 'drv', 'drv_m0.overlay.dts')],
                    dt_run.search_path(['emu_m0']), '--image', 'drv_m0', bindings=[bindings], cc=ARM_CC)
    facts = {}
    for name in ('devicetree_facts.h', 'devicetree_generated.h'):
        with open(os.path.join(out, name), encoding='utf-8') as f:
            facts.update((n, int(v, 0)) for n, v in re.findall(r'^#define (KW_DT_\w+) +(0x[0-9a-f]+|\d+)', f.read(), re.M))
    include = dt_run.headers(os.path.join(out, 'include'), [bindings])
    models = [path('tests', 'models', f) for f in ('regtest_model.c', 'busmaster_model.c', 'kw_regfile.c')]
    library = os.path.join(out, 'libmodels.so')
    dt_run.must([host_cc, '-shared', '-fPIC', '-O1', *WARN, '-DKW_CPU_KIND=KW_CPU_KIND_HOST', '-DKW_CFG_SIM_BUS=1',
                 '-DKW_CFG_NUM_CORES=1', '-I' + path('include'), '-I' + path('arch', 'sim'),
                 '-I' + path('tests', 'models'), *models, '-o', library])
    elf = os.path.join(out, 'core_m0.elf')
    dirs = [out, include, *(path(*d.split('/')) for d in (
        'include', 'arch/arm/include', 'lib/libc/include', 'soc/emu_m0', 'boards/emu_m0', 'drivers', 'tests/drivers/core',
        'tests/models', 'arch/sim', 'tests/emu/crt'))]
    sources = [*(path(*f.split('/')) for f in (
        'tests/emu/drv/start_irq.S', 'tests/emu/drv/core_m0.c', 'tests/emu/crt/out.c', 'tests/drivers/core/regtest_drv.c',
        'drivers/core/kw_device.c', 'drivers/core/kw_irq.c', 'drivers/core/kw_drv_wait.c')),
               os.path.join(out, 'devicetree_generated.c')]
    objects = []
    for source in sources:
        objects.append(os.path.join(out, os.path.basename(source) + '.o'))
        c = [] if source.endswith('.S') else [*WARN, '-DKW_CPU_KIND=KW_CPU_KIND_CM0', '-DKW_CFG_NUM_CORES=1',
                                              '-include', 'kw/kw_config.h', *('-I' + d for d in dirs)]
        dt_run.must([ARM_CC, *CPU, *c, '-c', source, '-o', objects[-1]])
    dt_run.must([ARM_CC, *CPU, '-Wl,-T,' + path('tests', 'emu', 'crt', 'link.ld'), '-Wl,--gc-sections', *objects, '-lgcc',
                 '-o', elf])
    return elf, library, facts


def run(elf, library, facts, wrong_wire=0):
    """One run; the device is wired to its line + wrong_wire. Returns (why it ended, exit code, violations)."""
    machine = Machine(1)
    machine.map_rom(0, 0x40000)                                 # tests/emu/crt/link.ld
    machine.map_ram(0x20000000, 0x40000, fill=0xA5)
    devices.Console(CONSOLE).attach(machine)
    sim = KwSim(machine, library, cycles_per_us=8, time_reg=TIME)
    sim.attach('regtest', facts['KW_DT_RT0_REG_BASE'], facts['KW_DT_RT0_REG_SIZE'],
               irqs=[facts['KW_DT_RT0_IRQ'] + wrong_wire], params=[REQUEST_LINE + 1])
    sim.attach('busmaster', facts['KW_DT_BM0_REG_BASE'], facts['KW_DT_BM0_REG_SIZE'], irqs=[facts['KW_DT_BM0_IRQ']])
    machine.load_elf(elf)
    machine.reset()
    why = sim.run(MAX_STEPS)
    print(f'{why}, exit code {machine.exit_code}, {machine.cores[0].steps} instructions, {sim._now(None)} us, '
          f'{sim.dma_reads} device reads, {sim.dma_writes} device writes, violations {sim.violations}')
    return why, machine.exit_code, sim.violations


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--out', help='directory for the files that are built; default: a temporary one')
    a = p.parse_args()
    host_cc = next((c for c in (os.environ.get('CC'), 'cc', 'gcc', 'clang') if c and shutil.which(c)), None)
    if not host_cc or not shutil.which(ARM_CC):
        print('no ' + ('C compiler of the host' if not host_cc else ARM_CC))
        return 77
    with tempfile.TemporaryDirectory(prefix='kwdrv-') as temporary:
        out = a.out or temporary
        os.makedirs(out, exist_ok=True)
        elf, library, facts = build(out, host_cc)
        good = run(elf, library, facts) == ('exit', 0, [])
        with open(path('tests', 'emu', 'drv', 'core_m0.c'), encoding='utf-8') as f:
            seen = next(n for n, line in enumerate(f, 1) if 'the wrong wire is seen here' in line)
        why, code, _ = run(elf, library, facts, wrong_wire=1)
        control = why == 'exit' and code == seen
    print('program: ' + ('ok' if good else 'FAILED') + '; negative control: ' +
          ('ok' if control else f'FAILED: it did not end at line {seen}'))
    return 0 if good and control else 1


if __name__ == '__main__':
    sys.exit(main())

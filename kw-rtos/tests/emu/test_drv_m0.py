#!/usr/bin/env python3
"""The driver core as real machine code of the Cortex-M0 and the Cortex-M3: tests/emu/drv/core_m0.c on scripts/kwemu, with
the C models of tests/models as its hardware (kwsim.py).

  test_drv_m0.py [--out DIR]                  prints the cycles of the paths into a driver, too

Builds the devicetree of board emu_m0 with the overlay drv/drv_m0.overlay.dts, the program and the shared library of
the models, then runs the program twice: with the hardware as the devicetree describes it, where it has to end with
exit code 0 and without a violation, and once with the device wired to another interrupt line. That is the negative
control: no completion reaches the handler, so the program has to end with the line of the check that saw it.
A third run counts cycles (no wait states): a class call must stay one jump through the table of the device,
and the dispatch of an interrupt line three loads and one jump. All that once per CPU.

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
from kwemu import Elf, Machine, devices                                         # noqa: E402
from kwsim import KwSim                                                         # noqa: E402

ARM_CC = 'arm-none-eabi-gcc'
WARN = '-std=c11 -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wundef'.split()
OPTIONS = '-mthumb -Os -ffreestanding -ffunction-sections -fdata-sections -nostdlib'.split()
CONSOLE, TIME, REQUEST_LINE = 0x40000000, 0x40002000, 12        # as in drv/core_m0.c
                                                                # drv/core_m0.c와 같다.
MAX_STEPS = 5_000_000                                           # the program needs about 150,000
                                                                # 프로그램에 약 150,000이 필요하다.
# CPU: (its kind, arguments of the simulator, most cycles of each path: what was measured with GCC 13.3, + 2 %; with another
# compiler they are printed, not tested).
# CPU별로 (종류, 시뮬레이터 인수, 경로별 최대 사이클 수)를 둔다. GCC 13.3에서 측정한 값에 2%를 더했다. 다른 컴파일러에서는 검사
# 없이 출력만 한다.
CPUS = {
    'cortex-m3': ('KW_CPU_KIND_CM3', {'cpu': 'cortex-m3', 'irqs': 32, 'prio_bits': 3}, {
        'class call above a direct call': 4, 'dispatch, entry to the handler of the driver': 18,
        'kw_dev_get()': 71, 'kw_dev_put()': 62, 'kw_dev_get() of a module': 297, 'kw_dev_put() of a module': 141}),
    'cortex-m0': ('KW_CPU_KIND_CM0', {}, {
        'class call above a direct call': 3, 'dispatch, entry to the handler of the driver': 21,
        'kw_dev_get()': 93, 'kw_dev_put()': 87, 'kw_dev_get() of a module': 322, 'kw_dev_put() of a module': 175}),
}
PATHS = ('path_direct', 'path_class_call', 'path_get', 'path_put', 'path_module_get', 'path_module_put')     # in drv/core_m0.c
    # drv/core_m0.c에 있다.


def path(*parts):
    return os.path.join(ROOT, *parts)


def build(out, host_cc, cpu):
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
        'drivers/core/kw_device.c', 'drivers/core/kw_irq.c', 'drivers/core/kw_drv_wait.c',
        'drivers/core/kw_dma_map.c')),
               os.path.join(out, 'devicetree_generated.c')]
    objects = []
    for source in sources:
        objects.append(os.path.join(out, os.path.basename(source) + '.o'))
        c = [] if source.endswith('.S') else [*WARN, '-DKW_CPU_KIND=' + CPUS[cpu][0], '-DKW_CFG_NUM_CORES=1',
                                              '-DKW_CFG_MODULES=1', '-DKW_CFG_DRIVER_MODULES=1',
                                              '-DKW_CFG_LOCK_STATS=1',      # core_m0.c defines the locks: not in place
                                                  # core_m0.c에서 잠금을 정의하므로 제자리 구현은 쓰지 않는다.
                                              '-include', 'kw/kw_config.h', *('-I' + d for d in dirs)]
        dt_run.must([ARM_CC, '-mcpu=' + cpu, *OPTIONS, *c, '-c', source, '-o', objects[-1]])
    dt_run.must([ARM_CC, '-mcpu=' + cpu, *OPTIONS, '-Wl,-T,' + path('tests', 'emu', 'crt', 'link.ld'), '-Wl,--gc-sections',
                 '-Wl,--defsym=__kw_image_start=0,--defsym=__kw_image_end=__data_load',         # kw/linker.h: what is firmware
                     # 펌웨어의 범위는 kw/linker.h에서 정한다.
                 *objects, '-lgcc', '-o', elf])
    return elf, library, facts


def run(cpu, elf, library, facts, wrong_wire=0, trace=None):
    """One run; the device is wired to its line + wrong_wire. trace: function(core, pc), and the run counts cycles.
    Returns (why it ended, exit code, violations)."""
    machine = Machine(1, schedule='cycles' if trace else 'lockstep', **CPUS[cpu][1])
    machine.map_rom(0, 0x40000)                                 # tests/emu/crt/link.ld
                                                                # tests/emu/crt/link.ld 참조
    machine.map_ram(0x20000000, 0x40000, fill=0xA5)
    devices.Console(CONSOLE).attach(machine)
    sim = KwSim(machine, library, cycles_per_us=8, time_reg=TIME)
    sim.attach('regtest', facts['KW_DT_RT0_REG_BASE'], facts['KW_DT_RT0_REG_SIZE'],
               irqs=[facts['KW_DT_RT0_IRQ'] + wrong_wire], params=[REQUEST_LINE + 1])
    sim.attach('busmaster', facts['KW_DT_BM0_REG_BASE'], facts['KW_DT_BM0_REG_SIZE'], irqs=[facts['KW_DT_BM0_IRQ']])
    machine.load_elf(elf)
    machine.reset()
    if trace:
        machine.trace = lambda index, pc, text: trace(machine.cores[index], pc)
    why = sim.run(MAX_STEPS)
    print(f'{why}, exit code {machine.exit_code}, {machine.cores[0].steps} instructions, {sim._now(None)} us, '
          f'{sim.dma_reads} device reads, {sim.dma_writes} device writes, violations {sim.violations}')
    return why, machine.exit_code, sim.violations


def paths(cpu, elf, library, facts):
    """Cycles of the paths of core_m0.c: {name: cycles}."""
    symbols = Elf(elf)
    address = {name: symbols.symbol(name) & ~1 for name in (*PATHS, 'kw_irq_dispatch', 'regtest_isr')}
    names = {a: n for n, a in address.items()}
    begin, whole, dispatch, back = {}, {}, [], {}

    def trace(core, pc):
        if pc in back:                                          # the first instruction behind the call of a path
                                                                # 경로 호출 직후의 첫 명령
            done = back.pop(pc)
            whole[done] = core.cycles - begin[done]
        name = names.get(pc)
        if name in PATHS:
            begin[name], back[core.lr & ~1] = core.cycles, name
        elif name == 'kw_irq_dispatch':
            begin[name] = core.cycles
        elif name == 'regtest_isr' and (symbols.symbol_at(core.lr) or ' ')[0] == 'kw_irq_dispatch':     # not a poll
            # 폴링이 아니다.
            dispatch.append(core.cycles - begin['kw_irq_dispatch'])
    good = run(cpu, elf, library, facts, trace=trace) == ('exit', 0, [])
    if not good or len(whole) != len(PATHS) or len(set(dispatch)) != 1:
        return None
    return {'class call above a direct call': whole['path_class_call'] - whole['path_direct'],
            'dispatch, entry to the handler of the driver': dispatch[0],
            'kw_dev_get()': whole['path_get'], 'kw_dev_put()': whole['path_put'],
            'kw_dev_get() of a module': whole['path_module_get'], 'kw_dev_put() of a module': whole['path_module_put']}


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--out', help='directory for the files that are built; default: a temporary one')
    a = p.parse_args()
    host_cc = next((c for c in (os.environ.get('CC'), 'cc', 'gcc', 'clang') if c and shutil.which(c)), None)
    if not host_cc or not shutil.which(ARM_CC):
        print('no ' + ('C compiler of the host' if not host_cc else ARM_CC))
        return 77
    with tempfile.TemporaryDirectory(prefix='kwdrv-') as temporary:
        results = [check(cpu, os.path.join(a.out or temporary, cpu), host_cc) for cpu in CPUS]
    return 0 if all(results) else 1


def check(cpu, out, host_cc):
    """All runs of one CPU. Returns True if they are good."""
    os.makedirs(out, exist_ok=True)
    elf, library, facts = build(out, host_cc, cpu)
    good = run(cpu, elf, library, facts) == ('exit', 0, [])
    with open(path('tests', 'emu', 'drv', 'core_m0.c'), encoding='utf-8') as f:
        seen = next(n for n, line in enumerate(f, 1) if 'the wrong wire is seen here' in line)
    why, code, _ = run(cpu, elf, library, facts, wrong_wire=1)
    control = why == 'exit' and code == seen
    cycles, limits = paths(cpu, elf, library, facts), CPUS[cpu][2]
    same = dt_run.run([ARM_CC, '-dumpfullversion'])[1].startswith('13.3')
    short = cycles is not None and (not same or all(cycles[name] <= most for name, most in limits.items()))
    for name, n in (cycles or {}).items():
        print(f'{cpu}: {name}: {n} cycles, at most {limits[name]}' + ('' if same else ' with GCC 13.3'))
    print(f'{cpu}: program: ' + ('ok' if good else 'FAILED') + '; negative control: ' +
          ('ok' if control else f'FAILED: it did not end at line {seen}') + '; paths: ' + ('ok' if short else 'FAILED'))
    return good and control and short


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""The driver of the DMA-330 as real Cortex-M3 and Cortex-M0 machine code: tests/emu/drv/dma_pl330/main.c on
scripts/kwemu, with tests/models/pl330_model.c as the controller and dmadev_model.c as the peripheral (kwsim.py).

  test_dma_pl330_m0.py [--out DIR]          prints the cycles of kw_dma_start(), too

Runs the program on two builds of the controller: with a secure manager it copies 65,536 bytes of memory, with a
non-secure one it receives 4,102 bytes from the peripheral. The program compares what the driver has written for the
controller with constants; here scripts/kwpl330.py reads the same bytes from the memory of the machine, and the data are
compared. Negative control: on a controller with one channel the program that needs the second one has to end with the
line of the check that saw it, and nothing may have moved.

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
import kwpl330                                                                  # noqa: E402
from kwemu import Elf, Machine, devices                                         # noqa: E402
from kwsim import KwSim                                                         # noqa: E402

ARM_CC = 'arm-none-eabi-gcc'
WARN = '-std=c11 -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wundef'.split()
OPTIONS = '-mthumb -Os -ffreestanding -ffunction-sections -fdata-sections -nostdlib'.split()
CONSOLE, TIME, PERIPHERAL, MEMORY = 0x40000000, 0x40002000, 0x40001000, 0x80000000     # as in main.c
    # main.c와 같다.
MAX_STEPS = 3_000_000
# CPU: (its kind, arguments of the simulator, most cycles of kw_dma_start(), GCC 13.3: what was measured, + 2 %).
# CPU별로 (종류, 시뮬레이터 인수, kw_dma_start()의 최대 사이클 수)를 둔다. GCC 13.3에서 측정한 값에 2%를 더했다.
CPUS = {'cortex-m3': ('KW_CPU_KIND_CM3', {'cpu': 'cortex-m3', 'irqs': 32, 'prio_bits': 3}, {'copy': 864, 'receive': 1162}),
        'cortex-m0': ('KW_CPU_KIND_CM0', {}, {'copy': 1077, 'receive': 1445})}
SUMMARY = {'copy': '38 bytes, channel 0, secure, memory to memory: 0x80001000 -> 0x80002000, 1024 x 16 units of 4 bytes = 65536 bytes',
           'receive': '64 bytes, channel 1, non-secure, burst requests of interface 3: 0x40001000 -> 0x80003000, '
                      '1025 x 4 units of 1 bytes + 2 units = 4102 bytes'}


def path(*parts):
    return os.path.join(ROOT, *parts)


def build(cpu, out, host_cc):
    """Returns the ELF file, the library of the models and the numbers of the devicetree: {KW_DT_<name>: value}."""
    program = path('tests', 'emu', 'drv', 'dma_pl330')
    dt_run.generate(out, [path('boards', 'emu_m0', 'board.dts'), os.path.join(program, 'dma_pl330.overlay.dts')],
                    dt_run.search_path(['emu_m0']), '--image', 'dma_pl330', cc=ARM_CC)
    with open(os.path.join(out, 'devicetree_generated.h'), encoding='utf-8') as f:
        facts = {n: int(v, 0) for n, v in re.findall(r'^#define (KW_DT_\w+) +(0x[0-9a-f]+|\d+)', f.read(), re.M)}
    include = dt_run.headers(os.path.join(out, 'include'))
    library = os.path.join(out, 'libmodels.so')
    dt_run.must([host_cc, '-shared', '-fPIC', '-O1', *WARN, '-I' + path('arch', 'sim'), '-I' + path('tests', 'models'),
                 path('tests', 'models', 'pl330_model.c'), path('tests', 'models', 'dmadev_model.c'), '-o', library])
    dirs = [out, include, *(path(*d.split('/')) for d in (
        'include', 'arch/arm/include', 'lib/libc/include', 'soc/emu_m0', 'boards/emu_m0', 'drivers', 'tests/emu/crt'))]
    sources = [os.path.join(program, 'main.c'), os.path.join(out, 'devicetree_generated.c'), *(path(*f.split('/')) for f in (
        'tests/emu/crt/start.S', 'tests/emu/crt/out.c', 'drivers/core/kw_device.c', 'drivers/core/kw_irq.c',
        'drivers/core/kw_drv_wait.c', 'drivers/core/kw_dma_map.c', 'lib/guard/kw_guard.c', 'drivers/dma/dma_core.c',
        'drivers/dma/pl330.c'))]
    objects = []
    for source in sources:
        objects.append(os.path.join(out, os.path.basename(source) + '.o'))
        c = [] if source.endswith('.S') else [*WARN, '-DKW_CPU_KIND=' + CPUS[cpu][0], '-DKW_CFG_NUM_CORES=1',
                                              '-DKW_CFG_LOCK_STATS=1',      # main.c defines the locks: not in place
                                                  # main.c에 잠금을 정의하므로 제자리 구현은 쓰지 않는다.
                                              '-include', 'kw/kw_config.h', *('-I' + d for d in dirs)]
        dt_run.must([ARM_CC, '-mcpu=' + cpu, *OPTIONS, *c, '-c', source, '-o', objects[-1]])
    elf = os.path.join(out, 'dma_pl330.elf')
    image = '-Wl,--defsym=__kw_image_start=0,--defsym=__kw_image_end=__data_load'         # kw/linker.h: what is firmware
        # 펌웨어의 범위는 kw/linker.h에서 정한다.
    dt_run.must([ARM_CC, '-mcpu=' + cpu, *OPTIONS, '-Wl,-T,' + path('tests', 'emu', 'crt', 'link.ld'), '-Wl,--gc-sections',
                 image, *objects, '-lgcc', '-o', elf])
    return elf, library, facts


def run(cpu, elf, library, facts, what, cycles=None, channels=8):
    """One run on a controller that is secure ('copy') or not ('receive'). cycles: a list for the cycles of kw_dma_start().
    Returns (exit code or why it ended otherwise, violations, the summary of the program, the data are right)."""
    machine = Machine(1, schedule='cycles' if cycles is not None else 'lockstep', **CPUS[cpu][1])
    machine.map_rom(0, 0x40000)                                 # tests/emu/crt/link.ld
                                                                # tests/emu/crt/link.ld 참조
    machine.map_ram(0x20000000, 0x40000, fill=0xA5)
    machine.map_ram(MEMORY, 0x20000)
    pattern = bytes((7 * i + (i >> 8) * 13 + 1) & 0xFF for i in range(0x1100))
    machine.write_bytes(MEMORY + 0x1000, pattern[:0x1000])
    devices.Console(CONSOLE).attach(machine)
    sim = KwSim(machine, library, cycles_per_us=8, time_reg=TIME)
    cr0 = (8 - 1) << 17 | (8 - 1) << 12 | (channels - 1) << 4 | (what == 'receive') << 2 | 1
    sim.attach('pl330', facts['KW_DT_DMA0_REG_BASE'], facts['KW_DT_DMA0_REG_SIZE'], irqs=[1, 1], params=[cr0, 0x0FFF7F72, 3, 0, 0, 1, 1])
    sim.attach('dmadev', PERIPHERAL, 0x10, irqs=[2], params=[1, 128, 4, 6, 8])     # 1 byte, 128 deep, bursts of 4, interface 3
        # 1바이트, 깊이 128, 버스트 길이 4, 인터페이스 3
    peripheral = sim.models[-1][1]
    symbols = Elf(elf)
    machine.load_elf(elf)
    machine.reset()
    if cycles is not None:
        entry, back = symbols.symbol('kw_dma_start') & ~1, {}

        def trace(index, pc, text):
            core = machine.cores[index]
            if pc in back:
                cycles.append(core.cycles - back.pop(pc))
            elif pc == entry:
                back[core.lr & ~1] = core.cycles
        machine.trace = trace
    fed, why = 0, 'max_steps'
    if what == 'receive':
        sim.lib.dmadev_requests(peripheral, 1, 0)
    for _ in range(MAX_STEPS // 256):
        if what == 'receive' and fed < 4102:                    # the data arrive while the program runs
                                                                # 프로그램 실행 중에 데이터가 도착한다.
            fed += sim.lib.dmadev_feed(peripheral, pattern[fed:fed + 40], min(40, 4102 - fed))
        why = sim.run(256)
        if why != 'max_steps':
            break
    at = int.from_bytes(machine.read_bytes(symbols.symbol('program'), 4), 'little')
    try:
        summary = kwpl330.check(bytes(machine.read_bytes(at, 65)), 65) if at >= 0x20000000 else 'no program'
    except kwpl330.ProgramError as e:
        summary = str(e)
    if what == 'copy':                                          # source and destination overlap: the first 4 KiB, 16 times
                                                                # 원본과 목적지가 겹친다. 처음 4 KiB를 16번 쓴다.
        right = bytes(machine.read_bytes(MEMORY + 0x2000, 0x10000)) == pattern[:0x1000] * 16
    else:
        right = bytes(machine.read_bytes(MEMORY + 0x3000, 4102)) == pattern[:4102]
    print(f'{cpu}, {what}: {why}, exit code {machine.exit_code}, {machine.cores[0].steps} instructions, {sim._now(None)} us, '
          f'violations {sim.violations}, {summary}, data {"right" if right else "WRONG"}')
    return machine.exit_code if why == 'exit' else why, sim.violations, summary, right


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--out', help='directory for the files that are built; default: a temporary one')
    a = p.parse_args()
    host_cc = next((c for c in (os.environ.get('CC'), 'cc', 'gcc', 'clang') if c and shutil.which(c)), None)
    if not host_cc or not shutil.which(ARM_CC):
        print('no ' + ('C compiler of the host' if not host_cc else ARM_CC))
        return 77
    with tempfile.TemporaryDirectory(prefix='kwdma-') as temporary:
        results = [check(cpu, os.path.join(a.out or temporary, cpu), host_cc) for cpu in CPUS]
    return 0 if all(results) else 1


def check(cpu, out, host_cc):
    """All runs of one CPU. Returns True if they are good."""
    os.makedirs(out, exist_ok=True)
    built = build(cpu, out, host_cc)
    good = short = True
    same = dt_run.run([ARM_CC, '-dumpfullversion'])[1].startswith('13.3')
    for what, limit in CPUS[cpu][2].items():
        cycles = []
        good &= run(cpu, *built, what, cycles) == (0, [], SUMMARY[what], True)
        print(f'{cpu}: kw_dma_start() for {what}: {cycles[:1]} cycles, at most {limit}' + ('' if same else ' with GCC 13.3'))
        short &= len(cycles) == 2 and (not same or cycles[0] <= limit)
    with open(path('tests', 'emu', 'drv', 'dma_pl330', 'main.c'), encoding='utf-8') as f:
        seen = next(n for n, line in enumerate(f, 1) if 'kw_dma_request(dev, chan' in line)
    code, violations, _, right = run(cpu, *built, 'receive', channels=1)
    control = (code, violations, right) == (seen, [], False)
    print(f'{cpu}: programs: {"ok" if good else "FAILED"}; negative control: {"ok" if control else "FAILED"}; '
          f'cycles: {"ok" if short else "FAILED"}')
    return good and control and short


if __name__ == '__main__':
    sys.exit(main())

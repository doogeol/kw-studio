#!/usr/bin/env python3
"""The life of a device whose driver is a module file, as machine code: firmware tests/target/drvmod on scripts/kwemu, with the C
model of the placeholder SPMI controller (tests/models, kwsim.py) as the hardware.

  run_drvmod.py STUB FIRMWARE MODULES [--out DIR] [--schedule S]

MODULES: the directory of drvmod_xspmi.kwm, drvmod_pair.kwm and plain.kwm. The firmware checks itself (tests/target/drvmod/main.c)
and ends with the exit code 0; the model reports every access that the hardware would not allow, a sequence of a sleeping
controller for example. Exit status: 0 good, 1 bad, 77 no compiler for the models."""
import argparse
import ctypes
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path[:0] = [os.path.join(HERE, 'kernel'), HERE]
from kwrun import Board, EmuError, Image, verdict                               # noqa: E402
from kwsim import KwSim                                                         # noqa: E402

FILES = ('drvmod_xspmi', 'drvmod_pair', 'plain')                                # the order of enum { DRIVER, PAIR, PLAIN }
    # enum { DRIVER, PAIR, PLAIN } 순서
FILE_RAM, FILE_ROOM = 0x60000000, 0x8000                                        # memory that the image does not know
    # 이미지가 모르는 메모리
CLOCKS = 0x40010000                                                             # drvmod.overlay.dts
    # drvmod.overlay.dts 참조
MAX_STEPS = 40_000_000                                                          # a run needs about 3,000,000
    # 한 번 실행에 약 3,000,000이 필요하다.


def models(out):
    """The shared library with the models, or None without a compiler."""
    cc = next((c for c in (os.environ.get('CC'), 'cc', 'gcc', 'clang') if c and shutil.which(c)), None)
    if not cc:
        return None
    os.makedirs(out, exist_ok=True)
    library = os.path.join(out, f'libxspmi-{os.getpid()}.so')
    sources = [os.path.join(ROOT, 'tests', 'models', f) for f in ('xspmi_model.c', 'spmi_bus_model.c', 'kw_regfile.c')]
    include = ['-I' + os.path.join(ROOT, *d.split('/')) for d in ('include', 'arch/sim', 'tests/models')]
    subprocess.run([cc, '-shared', '-fPIC', '-O1', '-std=c11', '-DKW_CPU_KIND=KW_CPU_KIND_HOST', '-DKW_CFG_SIM_BUS=1',
                    '-DKW_CFG_NUM_CORES=1', *include, *sources, '-o', library], check=True, timeout=120)
    return library


class Levels(KwSim):
    """An interrupt line whose level has fallen is not pending any more."""

    def _sync_irqs(self):
        for line, level in self.levels.items():
            if not level:
                self.machine.cores[0].clear_pending(line)
        super()._sync_irqs()


def run(stub, image, library, folder, schedule):
    """-> (why it ended, exit code, steps, violations)"""
    m = Board(stub, image, schedule=schedule)
    with open(os.path.join(os.path.dirname(image.path), 'gen', 'devicetree_generated.h'), encoding='utf-8') as f:
        facts = {n: int(v, 0) for n, v in re.findall(r'^#define KW_DT_SPMI0_(\w+)\s+(0x[0-9a-fA-F]+|\d+)', f.read(), re.M)}
    m.map_ram(CLOCKS, 0x20)
    m.map_ram(FILE_RAM, FILE_ROOM * len(FILES))
    sim = Levels(m, library, cycles_per_us=6)
    bus = sim.attach('spmi_bus')
    sim.attach('xspmi', facts['REG_BASE'], facts['REG_SIZE'], irqs=[facts['IRQ']], link=[bus])
    sim.lib.spmi_bus_model_add.restype = ctypes.c_void_p
    sim.lib.spmi_bus_model_add(bus, 2, 0, 0)                                    # SLAVE of main.c and pair.c
        # main.c와 pair.c의 SLAVE
    while m.var('ready') != 1:                                                  # the start code clears .bss
        # 시작 코드가 .bss를 지운다.
        if sim.run(20_000) != 'max_steps' or m.steps > MAX_STEPS:
            raise EmuError(f'the firmware does not start: exit code {m.exit_code}')
    for i, name in enumerate(FILES):
        with open(os.path.join(folder, name + '.kwm'), 'rb') as f:
            data = f.read()
        m.write_bytes(FILE_RAM + i * FILE_ROOM, data)
        m.write32(m.fw.symbol('file') + 8 * i, FILE_RAM + i * FILE_ROOM)
        m.write32(m.fw.symbol('file') + 8 * i + 4, len(data))
    m.set_var('go', 1)
    why = sim.run(MAX_STEPS, 64)
    return why, m.exit_code, m.steps, sim.violations


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('stub')
    p.add_argument('firmware')
    p.add_argument('modules')
    p.add_argument('--out', default='.')
    p.add_argument('--schedule', choices=('lockstep', 'cycles', 'random'), default='cycles')
    a = p.parse_args()
    image, library = Image(a.firmware), models(a.out)
    if library is None:
        print('no C compiler of the host')
        return 77
    text = f'{image.name}: {image.cores} cores, {a.schedule}'
    try:
        why, code, steps, violations = run(a.stub, image, library, a.modules, a.schedule)
    except EmuError as e:
        return verdict(False, f'{text}: {str(e)[:1500]}')
    finally:
        os.remove(library)
    where = f' (main.c, line {code - 0x100})' if code and 0x100 < code < 0xF000 else ''
    return verdict(why == 'exit' and code == 0, f'{text}: {why}, exit code {code}{where}, {steps} steps', violations)


if __name__ == '__main__':
    sys.exit(main())

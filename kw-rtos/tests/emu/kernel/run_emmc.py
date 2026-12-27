#!/usr/bin/env python3
"""The eMMC subsystem with a host driver as machine code: firmware tests/target/emmc on scripts/kwemu, with the C models of the
controller and of the device (tests/models, kwsim.py) as the hardware.

  run_emmc.py STUB FIRMWARE [--out DIR] [--schedule S] [--cc COMPILER] [--disturbed N] [--handler N] [--attach N] [--transfer N] [--recovery N]

The firmware probes, writes three blocks from an odd address and reads them back, and moves eight aligned blocks of a boot area.
Then three reads in a row are disturbed, so that the device is initialised again inside a call. Here the medium is compared
with what the program sent, and three depths are tested: of the handler of the driver, of the stack below kw_dev_init(1), and
below a call that recovers. A negative control is --disturbed 9: the program has to end with an error. Exit status: 0 good, 1 bad, 77 no compiler for the models."""
import argparse
import ctypes
import os
import re
import shutil
import subprocess
import sys

from kwrun import EmuError, Board, Image, verdict
from run_i2c import Levels
from run_stack import Follower

sys.path.append(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import ratchet                                                                  # noqa: E402

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
CPU_MHZ = 6                                                 # KW_CFG_CPU_HZ of the image
                                                            # 이미지의 KW_CFG_CPU_HZ
RD_CRC_BLOCK = 5                                            # struct emmc_card_fault, in words: the n-th block is corrupted; -1: off
                                                            # struct emmc_card_fault를 워드 단위로 본다. n번째 블록을 손상시키고
                                                            # -1이면 끈다.


def models(out):
    """The shared library with the models, or None without a compiler."""
    cc = next((c for c in (os.environ.get('CC'), 'cc', 'gcc', 'clang') if c and shutil.which(c)), None)
    if not cc:
        return None
    os.makedirs(out, exist_ok=True)
    library = os.path.join(out, f'libemmc-{os.getpid()}.so')
    sources = [os.path.join(ROOT, 'tests', 'models', f) for f in (
        'emmc_card_model.c', 'dw_mshc_model.c', 'dwcmshc_model.c', 'kw_regfile.c')]
    include = ['-I' + os.path.join(ROOT, *d.split('/')) for d in ('include', 'arch/sim', 'tests/models')]
    subprocess.run([cc, '-shared', '-fPIC', '-O1', '-std=c11', '-DKW_CPU_KIND=KW_CPU_KIND_HOST', '-DKW_CFG_SIM_BUS=1',
                    '-DKW_CFG_NUM_CORES=1', *include, *sources, '-o', library], check=True, timeout=120)
    return library


def content(n, seed):
    return bytes((i * 7 + (i >> 8) * 13 + seed) & 0xFF for i in range(n))


class Card:
    def __init__(self, sim):
        self.lib, self.model = sim.lib, sim.attach('emmc_card', params=[ord('A')])
        self.fault = (ctypes.c_int32 * 8).from_buffer(self.model)
        self.lib.emmc_card_peek.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p]
        self.lib.emmc_card_peek.restype = None

    def blocks(self, area, block, n):
        data = b''
        for i in range(n):
            one = ctypes.create_string_buffer(512)
            self.lib.emmc_card_peek(ctypes.addressof(self.model), area, block + i, one)
            data += one.raw
        return data


def run(a, image, library):
    """Returns the problems and the depths."""
    with open(os.path.join(os.path.dirname(image.path), 'gen', 'devicetree_generated.h'), encoding='utf-8') as text:
        f = {n: int(v, 0) for n, v in re.findall(r'^#define KW_DT_EMMC0_(\w+)\s+(0x[0-9a-fA-F]+|\d+)', text.read(), re.M)}
    m = Board(a.stub, image, schedule=a.schedule)
    m.map_ram(0x40010000, 0x20)                             # the clock controller
                                                            # 클록 컨트롤러
    sim = Levels(m, library, cycles_per_us=CPU_MHZ)
    card = Card(sim)
    line = f['IRQ']
    dw = bool(m.fw.symbol('dw_mshc_api'))
    params = [104_000_000, 0, 0, 32] if dw else [5, 0, 50_000_000, 0x500, 0, 5, 104_000_000]
    if not dw:
        params[1] = 1 << 18 | 1 << 19                       # 8 lines, ADMA2
                                                            # 라인 8개와 ADMA2
    sim.attach('dw_mshc' if dw else 'dwcmshc', f['REG_BASE'], f['REG_SIZE'], irqs=[line],
               params=params, link=[card.model])
    follower = Follower(m, m.fw.symbol('kw_arch_hstack') + image.options['HANDLER_STACK_SIZE'])

    def until(stage, disturbed=0, limit=12_000):
        """Runs to a stage; None: to the end. disturbed: so many reads get a wrong CRC, one after the other."""
        for _ in range(limit):
            if stage is not None and m.var('stage') == stage:
                return
            if disturbed and card.fault[RD_CRC_BLOCK] == -1:
                card.fault[RD_CRC_BLOCK] = 1                # the second block of the next read
                                                            # 다음 읽기의 두 번째 블록
                disturbed -= 1
            why = sim.run(256, 32)
            if why == 'exit':
                if stage is None and m.exit_code == 0:
                    return
                raise EmuError(f'exit code {m.exit_code:#x} in stage {m.var("stage")}; {sim.violations[:3]}')
            if why != 'max_steps':
                raise EmuError(f'{why} in stage {m.var("stage")}')
        raise EmuError(f'waited in vain for stage {stage}: {[hex(c.pc) for c in m.cores]}; {sim.violations[:3]}')

    until(1)
    until(2)
    problems = []
    if card.blocks(0, 100, 3) != content(3 * 512, 1) or card.blocks(1, 8, 8) != content(8 * 512, 2):
        problems.append('the medium holds something else')
    m.set_var('stage', 3)
    until(None, disturbed=image.options['EMMC_RETRIES'] + 1 if a.disturbed is None else a.disturbed)
    if card.fault[RD_CRC_BLOCK] != -1:
        problems.append('not every planted fault was met')
    depths = {'handler': follower.deepest.get(16 + line, 0), 'attach': m.var('used_attach'), 'transfer': m.var('used_transfer'),
              'recovery': m.var('used_recovery')}
    if not depths['handler']:
        problems.append('the handler of the driver has not run')
    if follower.odd:
        problems.append(f'entered with a stack pointer that is no multiple of 8: {sorted(follower.odd)}')
    for name, limit in (('handler', a.handler), ('attach', a.attach), ('transfer', a.transfer), ('recovery', a.recovery)):
        if depths[name] > limit:
            problems.append(f'{name}: {depths[name]} bytes, limit {limit}')
    if image.options['MMC_DMA'] and not sim.dma_writes:
        problems.append('no DMA')
    return problems + sim.violations, depths, m.steps


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('stub')
    p.add_argument('firmware')
    p.add_argument('--out', default='.')
    p.add_argument('--schedule', choices=('lockstep', 'cycles', 'random'), default='cycles')
    p.add_argument('--disturbed', type=int, help='reads that go wrong in a row; default: one more than the repeats of a chunk')
    p.add_argument('--handler', type=int, default=176)      # of the 184 bytes that a priority level has
                                                            # 우선순위 한 단계에 할당된 184바이트 중
    # Defaults: 930 and 475 with GCC 13.3, else the figures of include/kw/emmc.h and of doc/drivers/mmc.md, 950 and 510.
    # 기본값은 GCC 13.3에서 930과 475다. 다른 컴파일러에서는 include/kw/emmc.h와 doc/drivers/mmc.md의 수치인 950과 510을 쓴다.
    p.add_argument('--attach', type=int)
    p.add_argument('--transfer', type=int)
    p.add_argument('--cc', default='arm-none-eabi-gcc', help='the compiler of the firmware: the limits measured with GCC 13.3 hold for that one')
    p.add_argument('--recovery', type=int, default=640)
    a = p.parse_args()
    a.attach, a.transfer = a.attach or ratchet.pick(930, 950, a.cc), a.transfer or ratchet.pick(475, 510, a.cc)
    image, library = Image(a.firmware), models(a.out)
    if library is None:
        print('no C compiler of the host')
        return 77
    try:
        problems, depths, steps = run(a, image, library)
    except EmuError as e:
        return verdict(False, f'{image.name}: {str(e)[:1500]}')
    finally:
        os.remove(library)
    return verdict(True, f'{image.name}: {image.cores} cores: bytes of stack: ' +
                   ', '.join(f'{n} {used}' for n, used in depths.items()) + f'; {steps} steps', problems)


if __name__ == '__main__':
    sys.exit(main())

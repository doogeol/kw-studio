#!/usr/bin/env python3
"""samples/emmc_fs on scripts/kwemu with the C models of a controller and of an eMMC (those of run_emmc.py).

  run_emmc_fs.py STUB KEEP FORMAT [--out DIR]

KEEP is the sample as it is built by default: a medium that it cannot mount, blank or with data of somebody else, stays as it is,
byte for byte, and the console says why. FORMAT is built with KW_SAMPLE_EMMC_FS_FORMAT: it formats the blank one, and KEEP then
finds the files there. Exit status: 0 good, 1 bad, 77 no compiler for the models."""
import argparse
import ctypes
import os
import sys

from kwrun import EmuError, Board, Image, verdict
from run_emmc import CPU_MHZ, Card, content, models
from run_i2c import Levels

FIRST, BLOCKS = 0x100000 // 512, 0x40000 // 512             # the partition: tests/target/emmc/fs.overlay.dts
                                                            # 파티션은 tests/target/emmc/fs.overlay.dts에 있다.
EIO = -13                                                   # KW_EIO


def start(a, image, library, medium):
    """Runs the image until it ends its demo or has written a line. Returns (result, starts, lines, console, medium)."""
    m = Board(a.stub, image, schedule='cycles')
    m.map_ram(0x40010000, 0x20)                             # the clock controller
                                                            # 클록 컨트롤러
    sim = Levels(m, library, cycles_per_us=CPU_MHZ)
    card = Card(sim)
    sim.lib.emmc_card_poke.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p]
    sim.lib.emmc_card_poke.restype = None
    for i in range(0, len(medium), 512):
        if any(medium[i:i + 512]):                          # a block that was never written reads as zeros
                                                            # 쓴 적 없는 블록은 0으로 읽힌다.
            sim.lib.emmc_card_poke(ctypes.addressof(card.model), 0, FIRST + i // 512, medium[i:i + 512])
    sim.attach('dw_mshc', 0x40011000, 0x1000, irqs=[9], params=[104_000_000, 0, 0, 32], link=[card.model])
    for _ in range(20_000):
        why = sim.run(4096, 32)
        if why != 'max_steps':
            raise EmuError(f'{image.name}: {why}, console {m.console.text!r}')
        if '\n' in m.console.text and m.var('emmc_fs_lines') or 'ended: ' in m.console.text and m.console.text.endswith('\n'):
            break                                           # before the first line the variables are not set up yet
                                                            # 첫 줄 전에는 변수가 아직 초기화되지 않았다.
    else:
        raise EmuError(f'{image.name}: no end, console {m.console.text!r}')
    if sim.violations:
        raise EmuError(f'{image.name}: {sim.violations[:3]}')
    return (ctypes.c_int32(m.var('emmc_fs_result')).value, m.var('emmc_fs_starts'), m.var('emmc_fs_lines'), m.console.text,
            card.blocks(0, FIRST, BLOCKS))


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('stub')
    p.add_argument('keep')
    p.add_argument('format')
    p.add_argument('--out', default='.')
    a = p.parse_args()
    library = models(a.out)
    if library is None:
        print('no C compiler of the host')
        return 77
    keep, formats, problems = Image(a.keep), Image(a.format), []
    blank = bytes(BLOCKS * 512)
    try:
        for name, medium in ('blank', blank), ('foreign', content(8192, 3) + blank[8192:]):
            result, _, lines, text, after = start(a, keep, library, medium)
            if after != medium:
                problems.append(f'{name}: the medium was changed')
            if result != EIO or lines or 'cannot be mounted: -13\nnothing was erased.' not in text:
                problems.append(f'{name}: result {result}, console {text!r}')
        result, starts, lines, text, medium = start(a, formats, library, blank)
        if (result, starts, lines) != (0, 1, 1) or 'formatting it' not in text:
            problems.append(f'format: result {result}, {starts} starts, {lines} lines, console {text!r}')
        result, starts, lines, text, _ = start(a, keep, library, medium)
        if (result, starts, lines) != (0, 2, 1) or 'cannot be mounted' in text:
            problems.append(f'formatted: result {result}, {starts} starts, {lines} lines, console {text!r}')
    except EmuError as e:
        return verdict(False, str(e)[:1500])
    finally:
        os.remove(library)
    return verdict(True, 'emmc_fs: two media left alone, a blank one formatted on request and mounted again', problems)


if __name__ == '__main__':
    sys.exit(main())

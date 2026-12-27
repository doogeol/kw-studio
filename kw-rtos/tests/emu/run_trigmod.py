#!/usr/bin/env python3
"""Modules that use a trigger of the firmware, as machine code: firmware tests/target/trig/trigmod.c on scripts/kwemu.

  run_trigmod.py STUB FIRMWARE MODULES [--schedule S] [--seed N]

MODULES: the directory of trigmod_scene.kwm and trigmod_left.kwm. The firmware checks itself and ends with the exit code 0.
Exit status: 0 good, 1 bad."""
import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, 'kernel'))
from kwrun import Board, EmuError, Image, verdict                               # noqa: E402

FILES = ('trigmod_scene', 'trigmod_left')                                       # the order of enum { SCENE, LEFT }
    # enum { SCENE, LEFT } 순서
FILE_RAM, FILE_ROOM = 0x60000000, 0x8000                                        # memory that the image does not know
    # 이미지가 모르는 메모리
MAX_STEPS = 40_000_000
WANT = {'scenes': 6, 'lefts': 6, 'refused': 2, 'busy_rounds': 20}


def run(m, folder):
    """-> why it ended"""
    m.map_ram(FILE_RAM, FILE_ROOM * len(FILES))
    while m.var('ready') != 1:                                                  # the start code clears .bss
        # 시작 코드가 .bss를 지운다.
        if m.run(20_000) != 'max_steps' or m.steps > MAX_STEPS:
            raise EmuError(f'the firmware does not start: exit code {m.exit_code}')
    for i, name in enumerate(FILES):
        with open(os.path.join(folder, name + '.kwm'), 'rb') as f:
            data = f.read()
        m.write_bytes(FILE_RAM + i * FILE_ROOM, data)
        m.write32(m.fw.symbol('file') + 8 * i, FILE_RAM + i * FILE_ROOM)
        m.write32(m.fw.symbol('file') + 8 * i + 4, len(data))
    m.set_var('go', 1)
    return m.run(MAX_STEPS)


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('stub')
    p.add_argument('firmware')
    p.add_argument('modules')
    p.add_argument('--schedule', choices=('lockstep', 'cycles', 'random'), default='lockstep')
    p.add_argument('--seed', type=int, default=1)
    a = p.parse_args()
    image = Image(a.firmware)
    m = Board(a.stub, image, schedule=a.schedule, seed=a.seed)
    text = f'{image.name}: {image.cores} cores, {a.schedule}'
    try:
        why = run(m, a.modules)
    except EmuError as e:
        return verdict(False, f'{text}: {str(e)[:1500]}')
    seen = {n: m.var(n) for n in (*WANT, 'frames')}
    code = m.exit_code
    where = f' (trigmod.c, line {code - 0x100})' if code and 0x100 < code < 0xF000 else ''
    return verdict(why == 'exit' and code == 0 and all(seen[n] == WANT[n] for n in WANT),
                   f'{text}: {why}, exit code {code}{where}, {m.steps} steps; ' + ', '.join(f'{n} = {v}' for n, v in seen.items()))


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""Loads a module file into a firmware of exports/main.c on scripts/kwemu.

  load.py STUB FIRMWARE.elf MODULE.kwm RESULT       exit status 0 iff kw_mod_load() returned RESULT (0: KW_OK)"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'emu', 'kernel'))
from kwrun import Board, Image                                                  # noqa: E402


def main(stub, firmware, module, want):
    m = Board(stub, Image(firmware))
    with open(module, 'rb') as f:
        data = f.read()
    if m.run(100_000, until=m.fw.symbol('main')) != 'until':                    # .bss is clear from here on
        # 여기부터 .bss가 0으로 초기화돼 있다.
        print('main() was not reached')
        return 1
    at = (m.fw.symbol('__kw_data_free_start') + 7) & ~7
    m.write_bytes(at, data)
    m.set_var('file', at)
    m.set_var('file_size', len(data))
    why = m.run(20_000_000)
    got = m.var('result')
    got -= (got >> 31) << 32
    print(f'{os.path.basename(firmware)} + {os.path.basename(module)}, {len(data)} bytes: {got} ({why}, exit code {m.exit_code})')
    return 0 if why == 'exit' and m.exit_code == 0 and got == int(want) else 1


if __name__ == '__main__':
    sys.exit(main(*sys.argv[1:]))

#!/usr/bin/env python3
"""Runs an image of tests/target/layout or tests/target/start on the simulator: a boot image of the latter on one
core, everything else on one core and on all cores of the board."""
import argparse
import os
import re
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'scripts'))
from kwemu import Machine, devices                                          # noqa: E402

CONSOLE, SMP, IPI_LINE = 0x40000000, 0x40001000, 31                         # soc/emu_m0/kw_soc.h
NO_TABLE = 0xFFFFFF00                   # in VTOR before the start: shows whether the start code writes it


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--facts', required=True, help='gen/devicetree_facts.h of the image')
    p.add_argument('--image', required=True, help='ELF file')
    p.add_argument('--start', action='store_true', help='the start code of arch/arm: check stack and VTOR of every core')
    a = p.parse_args()
    with open(a.facts, encoding='utf-8') as f:
        facts = {n: int(v, 0) for n, v in re.findall(r'^#define (KW_DT_\w+)\s+(0x[0-9a-fA-F]+|\d+)', f.read(), re.M)}
    failed, most = 0, facts['KW_DT_NUM_CPUS']
    if a.start:
        with open(os.path.join(os.path.dirname(a.facts), '..', 'kw_autoconf.cmake'), encoding='utf-8') as f:
            values = dict(re.findall(r'set\(CFG_(\w+) "(\d+)"\)', f.read()))
        most, stack = int(values['NUM_CORES']), int(values['HANDLER_STACK_SIZE'])
    for cores in range(1, most + 1):
        for schedule in ('lockstep', 'random'):
            m = Machine(ncores=cores, schedule=schedule, seed=1, vtor=a.start)
            m.map_rom(facts['KW_DT_ROM_BASE'], facts['KW_DT_ROM_SIZE'])
            m.map_ram(facts['KW_DT_CODE_RAM_BASE'], facts['KW_DT_CODE_RAM_SIZE'], fill=0xA5)
            m.map_ram(facts['KW_DT_DATA_RAM_BASE'], facts['KW_DT_DATA_RAM_SIZE'], fill=0xA5)
            console = devices.Console(CONSOLE).attach(m)
            devices.Smp(SMP, irq=IPI_LINE).attach(m)
            elf = m.load_elf(a.image)
            table = elf.symbol('__kw_image_start')
            m.reset(vector_table=table)
            for core in m.cores:
                core.vtor = NO_TABLE if a.start else core.vtor
            why = m.run(200_000)
            good = why == 'exit' and m.exit_code == 0 and console.text == 'layout ok\n'
            for i, core in enumerate(m.cores if a.start else ()):
                top = elf.symbol('kw_arch_hstack') + (i + 1) * stack
                if core.vtor != table or not top - stack < core.msp <= top:
                    print(f'core {i}: VTOR {core.vtor:#x}, expected {table:#x}; stack pointer {core.msp:#x}, expected '
                          f'{top - stack:#x}..{top:#x}')
                    good = False
            failed += not good
            print(f'{os.path.basename(a.image)} {cores} cores {schedule}: {why}, exit code {m.exit_code}, '
                  f'console {console.text!r}: {"ok" if good else "FAILED"}')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())

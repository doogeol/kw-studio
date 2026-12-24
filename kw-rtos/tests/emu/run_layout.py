#!/usr/bin/env python3
"""Runs an image of tests/target/layout on the simulator, from reset, on every number of cores up to that of the board.

The program checks itself. Checked from outside: core 0 has the vector table of the image and its own handler stack; every
other core, which this program does not release, waits in kw_arch_park, has touched neither VTOR nor its stack pointer."""
import argparse
import os
import re
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'scripts'))
from kwemu import Machine, devices                                          # noqa: E402

CONSOLE = 0x40000000                    # soc/emu_m0/kw_soc.h
NO_TABLE = 0xFFFFFF00                   # in VTOR before the start: shows who writes it


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('image', help='ELF file; gen/devicetree_facts.h and kw_autoconf.cmake lie beside it')
    a = p.parse_args()
    folder = os.path.dirname(os.path.abspath(a.image))
    with open(os.path.join(folder, 'gen', 'devicetree_facts.h'), encoding='utf-8') as f:
        facts = {n: int(v, 0) for n, v in re.findall(r'^#define (KW_DT_\w+)\s+(0x[0-9a-fA-F]+|\d+)', f.read(), re.M)}
    with open(os.path.join(folder, 'kw_autoconf.cmake'), encoding='utf-8') as f:
        values = dict(re.findall(r'set\(CFG_(\w+) "(\w+)"\)', f.read()))
    stack, vtor = int(values['HANDLER_STACK_SIZE']), values['VECTOR_MODE'] == 'KW_VECTOR_VTOR'
    failed = 0
    for cores in range(1, facts['KW_DT_NUM_CPUS'] + 1):
        for schedule in ('lockstep', 'random'):
            m = Machine(ncores=cores, schedule=schedule, seed=1, vtor=vtor)
            m.map_rom(facts['KW_DT_ROM_BASE'], facts['KW_DT_ROM_SIZE'])
            m.map_ram(facts['KW_DT_CODE_RAM_BASE'], facts['KW_DT_CODE_RAM_SIZE'], fill=0xA5)
            m.map_ram(facts['KW_DT_DATA_RAM_BASE'], facts['KW_DT_DATA_RAM_SIZE'], fill=0xA5)
            console = devices.Console(CONSOLE).attach(m)
            devices.Smp(facts['KW_DT_IPI_REG_BASE'], irq=facts['KW_DT_IPI_IRQ']).attach(m)
            elf = m.load_elf(a.image)
            table, top = elf.symbol('__kw_image_start'), elf.symbol('kw_arch_hstack') + stack
            m.reset(vector_table=table)
            for i, core in enumerate(m.cores):
                core.vtor = NO_TABLE if vtor else core.vtor
                core.msp = top - 8 * i                      # a core that does not set its own keeps this one
            why = m.run(200_000)
            good = why == 'exit' and m.exit_code == 0 and console.text == 'layout ok\n'
            for i, core in enumerate(m.cores):
                if i == 0:
                    right = top - stack < core.msp <= top and (not vtor or core.vtor == table)
                else:
                    right = (core.msp == top - 8 * i and (not vtor or core.vtor == NO_TABLE) and
                             m.symbolize(core.pc).startswith('kw_arch_park'))
                if not right:
                    print(f'core {i}: at {m.symbolize(core.pc)}, VTOR {core.vtor:#x} (table {table:#x}), '
                          f'stack pointer {core.msp:#x} (stack of core 0 ends at {top:#x})')
                    good = False
            failed += not good
            print(f'{os.path.basename(a.image)} {cores} cores {schedule}: {why}, exit code {m.exit_code}, '
                  f'console {console.text!r}: {"ok" if good else "FAILED"}')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())

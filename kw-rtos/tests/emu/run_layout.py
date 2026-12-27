#!/usr/bin/env python3
"""Runs an image of tests/target/layout on the simulator, from reset, on every number of cores up to that of the board.

The program checks itself. Checked from outside: core 0 has the vector table of the image and its own handler stack; every
other core, which this program does not release, waits in kw_arch_park, has touched neither VTOR nor its stack pointer."""
import argparse
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'kernel'))
from kwrun import Image, Machine, cpu_of, devices                           # noqa: E402

CONSOLE = 0x40000000                    # soc/emu_m0/kw_soc.h
                                        # soc/emu_m0/kw_soc.h 참조
NO_TABLE = 0xFFFFFF00                   # in VTOR before the start: shows who writes it
                                        # 시작 전에 VTOR에 넣어 누가 쓰는지 확인한다.


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('image', help='ELF file; gen/devicetree_facts.h and kw_autoconf.cmake lie beside it')
    a = p.parse_args()
    image = Image(a.image)
    facts, options = image.facts, image.options
    stack, vtor = options['HANDLER_STACK_SIZE'], options['VECTOR_MODE'] == 'KW_VECTOR_VTOR'
    failed = 0
    for cores in range(1, facts['KW_DT_NUM_CPUS'] + 1):
        for schedule in ('lockstep', 'random'):
            m = Machine(ncores=cores, schedule=schedule, seed=1, **cpu_of(facts, options))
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
                                                            # 자체 값을 설정하지 않는 코어는 이 값을 유지한다.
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

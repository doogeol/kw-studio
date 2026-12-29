#!/usr/bin/env python3
"""Run the linked ref_rv32 firmware from its initial jump up to main in Unicorn 2.

  python3 -B tests/emu/emu_rv_reset.py build/ref_rv32/images/*/*.elf

Check the shipped .bin with symbols from the corresponding ELF. This checks
hart zero's start-up only. No CLINT, PLIC, device MMIO or secondary hart.
"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'scripts'))
import kwelf  # noqa: E402


def check(path):
    from unicorn import Uc, UC_ARCH_RISCV, UC_MODE_RISCV32
    from unicorn.riscv_const import UC_RISCV_REG_MTVEC, UC_RISCV_REG_PC, UC_RISCV_REG_SP, UC_RISCV_REG_TP

    elf = kwelf.Elf(path)

    def sym(name):
        addr = elf.symbol(name)
        if addr is None:
            raise ValueError(f'missing symbol {name}')
        return addr

    if elf.machine != kwelf.EM_RISCV or elf.relocations():
        raise ValueError('expected a linked RISC-V image without relocations')
    start = sym('kw_vectors')
    if start != 0x10000000 or sym('kw_reset') % 4:
        raise ValueError('unexpected ref_rv32 entry point')

    u = Uc(UC_ARCH_RISCV, UC_MODE_RISCV32)
    u.mem_map(start, 0x20000)
    u.mem_map(0x20000000, 0x10000)
    u.mem_write(start, path.with_suffix('.bin').read_bytes())
    u.mem_write(0x20000000, b'\xa5' * 0x10000)

    def run_to(name):
        u.emu_start(u.reg_read(UC_RISCV_REG_PC), sym(name), count=250_000)
        if u.reg_read(UC_RISCV_REG_PC) != sym(name):
            raise ValueError(f'did not reach {name}')

    u.reg_write(UC_RISCV_REG_PC, start)
    run_to('kw_reset')
    run_to('kw_rv_hart_init')
    for name in ('bss', 'shared', 'data'):
        lo = sym(f'__kw_{name}_start')
        size = sym(f'__kw_{name}_end') - lo
        if size:
            want = u.mem_read(sym('__kw_data_load'), size) if name == 'data' else bytes(size)
            if u.mem_read(lo, size) != want:
                raise ValueError(f'{name} initialization failed')
    run_to('main')
    sp = u.reg_read(UC_RISCV_REG_SP)
    if not sym('__kw_hstack_start') < sp <= sym('__kw_hstack_end') or sp % 16:
        raise ValueError('handler stack')
    if u.reg_read(UC_RISCV_REG_TP) != sym('kw_rv_harts') or u.reg_read(UC_RISCV_REG_MTVEC) != sym('kw_rv_trap_table'):
        raise ValueError('hart record or trap vector')
    print(f'{path.name}: reached main at 0x{sym("main"):08x}, sp=0x{sp:08x}')


if __name__ == '__main__':
    if not sys.argv[1:]:
        sys.exit(__doc__)
    try:
        from unicorn import UcError
    except ImportError:
        sys.exit('Install Unicorn 2 with RISC-V support to run this check')
    for filename in sys.argv[1:]:
        try:
            check(Path(filename))
        except (OSError, ImportError, ValueError, kwelf.ElfError, UcError) as err:
            sys.exit(f'{filename}: {err}')

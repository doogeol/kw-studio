#!/usr/bin/env python3
"""Does the budget test see an additional jump through a pointer, lock, state read and slow way? Each row plants one defect in
one source file, compiles it with the exact command line of the image `paths`, links the image again and measures it: the
named path must miss its budget in the named column.

  planted_paths.py BOARD STUB MODULE BUILD-TREE COMPILER

Nothing in the build tree changes. Exit status: 0 every defect was noticed, 1 one was not, 2 a row does not fit the source
any more, 77 no host compiler for the models of the devices."""
import io
import os
import subprocess
import sys
import tempfile
from contextlib import redirect_stdout

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, '..', 'qemu')]
import planted                                                  # noqa: E402
import test_paths                                                               # noqa: E402
import drv_hw                                                                   # noqa: E402  (test_paths adds its path)

SYNC, IRQ, SERIAL, SPI = 'kernel/kw_sync.c', 'drivers/core/kw_irq.c', 'drivers/serial/serial_core.c', 'drivers/spi/xspi.c'
GIVE = 'int kw_sem_give(kw_sem_t *s)\n{\n'
# what is wrong, image, file, text, text in its place, -, path, column
# 잘못된 점, 이미지, 파일, 원문, 대체문, -, 경로, 열 순이다.
DEFECTS = [
    ('a call goes through a pointer', 'paths', SYNC, GIVE,
     'static int give(kw_sem_t *s);\nstatic int (*volatile hook)(kw_sem_t *s) = give;\n'
     'int kw_sem_give(kw_sem_t *s) { return hook(s); }\nstatic int give(kw_sem_t *s)\n{\n', None, 'kw_sem_give', 'jumps'),
    ('a lock is taken twice', 'paths', SYNC, GIVE, GIVE + '    kw_spin_unlock(&s->lock, kw_spin_lock(&s->lock));\n', None,
     'kw_sem_give', 'locks'),
    ('the dispatch asks for the state of the device', 'paths', IRQ, 'if (dev != NULL) {          /* a line is on',
     'if (dev != NULL && kw_dev_is_ready(dev)) {          /* a line is on', None, 'line to handler', 'reads'),
    ('a call has become slower', 'paths', SYNC, GIVE, GIVE + '    kw_barrier();\n    if (*(volatile uint32_t *)&s->max == 7u || '
     '*(volatile uint32_t *)&s->max == 9u)\n        return KW_EINVAL;\n', None, 'kw_sem_give', 'cycles'),
    ('a class asks for the state of its device again', 'paths', SERIAL, '    if (len > 0x7FFFFFFFu)\n        return KW_EINVAL;\n    while (done',
     '    if (len > 0x7FFFFFFFu || !kw_dev_is_ready(dev))\n        return KW_EINVAL;\n    while (done', None, 'kw_serial_write 1 B', 'reads'),
    ('a driver programs its controller for every transfer', 'paths', SPI, 'if (!kw_spi_cfg_is_new(&d->bus, cfg))',
     'if (!kw_spi_cfg_is_new(&d->bus, cfg) && cfg == NULL)', None,
     'kw_spi_transfer_held 4 B', 'cycles'),
]


def main(args):
    if len(args) != 5:
        print(__doc__)
        return 2
    board, stub, module, tree, compiler = args
    budgets, missed = test_paths.Budgets(), 0
    version = subprocess.run([compiler, '--version'], capture_output=True, text=True, check=True).stdout.split('\n')[0]
    if drv_hw.compiler() is None:
        print('no C compiler of the host')
        return 77
    for row in DEFECTS:
        path, column = row[6:]
        if column in test_paths.LIMITS and version != budgets.compiler:
            print(f'left out: {row[0]}: the limits belong to another compiler')
            continue
        with tempfile.TemporaryDirectory(prefix='kwplant-') as out, redirect_stdout(io.StringIO()) as said:
            elf = planted.plant(os.path.abspath(tree), compiler, row[:6], False, out)
            test_paths.compare(board, budgets, test_paths.measure(stub, elf, module), version)
        found = [line.strip() for line in said.getvalue().split('\n') if line.startswith(f'  {path}: ') and f' {column}, ' in line]
        missed += not found
        print(f'{"noticed" if found else "MISSED "} {row[0]}: {found[0][:110] if found else "within its budget"}')
    return 1 if missed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

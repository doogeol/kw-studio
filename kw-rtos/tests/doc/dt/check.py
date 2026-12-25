#!/usr/bin/env python3
"""The boards of this small tree have a correct devicetree, and the derived one differs in what its files say and in nothing
else.  check.py CC"""
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
GEN = [sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwdtgen.py'), 'board']


def facts(cc, board, chips, out):
    """Names and values of devicetree_facts.h, and the register base of the UART. chips: the chip, then its base."""
    pre = os.path.join(out, board + '.pre')
    chain = [x for chip in chips for x in ('-I', os.path.join(HERE, 'soc', chip))]
    subprocess.run([cc, '-E', '-x', 'assembler-with-cpp', '-nostdinc', '-undef', '-D__DTS__', '-I', os.path.join(ROOT, 'dts', 'common'),
                    *chain, '-I', os.path.join(HERE, 'soc'), '-o', pre, os.path.join(HERE, 'boards', 'demo_board', 'board.dts')], check=True)
    folder = os.path.join(out, board)
    subprocess.run([*GEN, pre, '-b', os.path.join(ROOT, 'dts', 'bindings'), '-b', os.path.join(HERE, 'dts', 'bindings'),
                    '--source-dir', ROOT, '-o', folder], check=True)
    with open(os.path.join(folder, 'devicetree_facts.h'), encoding='utf-8') as f:
        found = dict(line.split()[1:3] for line in f if line.startswith('#define KW_DT_') and len(line.split()) > 2)
    with open(os.path.join(folder, 'devicetree_generated.json'), encoding='utf-8') as f:
        json.load(f)
    with open(os.path.join(folder, 'devicetree_generated.h'), encoding='utf-8') as f:
        found['uart'] = next(line.split()[2] for line in f if line.startswith('#define KW_DT_COM0_REG_BASE'))
    return found


def main(cc):
    with tempfile.TemporaryDirectory() as out:
        base = facts(cc, 'demo_board', ['demo'], out)
        derived = facts(cc, 'demo_s_board', ['demo_s', 'demo'], out)
    differ = {n: (derived.get(n), base.get(n)) for n in {*base, *derived} if base.get(n) != derived.get(n)}
    want = {'KW_DT_DATA_RAM_SIZE': ('0x00008000', '0x00010000'), 'uart': ('0x40010000u', '0x40001000u')}
    print('demo_s_board against demo_board:', differ)
    return 0 if differ == want else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1]))

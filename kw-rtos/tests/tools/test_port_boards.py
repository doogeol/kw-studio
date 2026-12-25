#!/usr/bin/env python3
"""kw port check on every board of this tree and on one outside: nothing is missing. Builds the conformance image of each; a board
without a compiler is left out and named."""
import json
import os
import shutil
import unittest

import litetree
from tooltest import ROOT

import kwport
from kwcli import run

litetree.need('cmake', 'arm-none-eabi-gcc')


class Boards(litetree.LiteTest):
    def check(self, board, *args, app=None, status=0):
        """({id: status}, {id: detail}) of kw port check; status None: whatever it is."""
        r = self.kw('--app', app or self.app(), *args, 'port', 'check', board)
        if status is not None:
            self.assertEqual(r.returncode, status, r.stdout[-3000:] + r.stderr[-3000:])
        with open(self.path(f'app/build/{board}-make/port-check.json') if not shutil.which('ninja') else
                  self.path(f'app/build/{board}/port-check.json'), encoding='utf-8') as f:
            self.result = json.load(f)
        return ({x['id']: x['status'] for x in self.result['results']}, {x['id']: x['detail'] for x in self.result['results']})

    def good(self, board, chain, *args):
        status, detail = self.check(board, *args)
        self.assertEqual({i: detail[i] for i, s in status.items() if s == kwport.MISSING}, {})
        for rule in ('dangling', 'budget', 'erratum', 'identity') if chain > 1 else ():
            self.assertEqual(status['rule.derive.' + rule], kwport.DONE, detail['rule.derive.' + rule])

    def test_every_board(self):
        left_out = []
        for name, p in kwport.ports(run.Context(ROOT)).items():
            if p.arch == 'sim':
                continue
            with self.subTest(name):
                if p.arch != 'arm':
                    r = self.kw('--app', self.app(), 'port', 'check', name)
                    if r.returncode == 2:                                   # no compiler
                        left_out.append(name)
                        continue
                self.good(name, len(p.chain))
        if left_out:
            print('not built, no compiler: ' + ' '.join(left_out))

    def test_board_outside(self):
        root = shutil.copytree(os.path.join(ROOT, 'tests', 'tools', 'data', 'root_outside'), self.at('root'))
        self.good('far_m3', 2, '--root', root)

    def root(self, board, soc='', **files):
        """An extra root with board mine, derived from ref_m3, and chip mychip, derived from kwref_arm."""
        self.write('root/boards/mine/board.cmake', 'set(KW_BOARD_BASE ref_m3)\nset(KW_SOC mychip)\n' + board)
        self.write('root/soc/mychip/soc.cmake', 'set(KW_SOC_BASE kwref_arm)\nset(KW_BOARD_BOOT_CHIP_ID 0x5001)\n' + soc)
        for name, text in files.items():
            self.write('root/' + {'kw_soc': 'soc/mychip/kw_soc.h', 'dtsi': 'soc/mychip/soc.dtsi', 'budgets': 'boards/mine/budgets.conf',
                                  'dts': 'boards/mine/board.dts'}[name], text)
        return self.at('root')

    def missing(self, root, *ids):
        status, detail = self.check('mine', '--root', root, status=1)
        self.assertEqual({i for i, s in status.items() if s == kwport.MISSING}, set(ids), detail)
        return detail

    def test_what_the_compiler_and_the_linker_miss(self):
        """All mistakes that one pass of the compiler sees are named at once; a function is missed by the linker."""
        header = '#include <kwref_arm/kw_soc.h>\n#undef kw_soc_ipi_ack\n#undef KW_SOC_CORE_ID_FROM_MSP\n'
        detail = self.missing(self.root('', kw_soc=header), 'soc.ipi_ack', 'soc.core_id')
        self.assertIn('kw_soc_ipi_ack', detail['soc.ipi_ack'])
        self.write('root/soc/mychip/kw_soc.h', '#include <kwref_arm/kw_soc.h>\n')
        self.missing(self.root('set(KW_BOARD_CONFIG KW_CFG_BOARD_CLOCK_INIT=1)\n'), 'board.clock_init')

    def test_the_memory_of_a_derivative(self):
        """A budget that comes from the base and is above the smaller RAM of the derivative."""
        small = '#include <kwref_arm/soc.dtsi>\n&data_ram { reg = <0x20000000 0x8000>; };\n'
        detail = self.missing(self.root('', dtsi=small), 'rule.derive.budget')
        self.assertIn('ram=65472', detail['rule.derive.budget'])

    def test_foreign_numbers(self):
        """The identity of a board that has nothing to do with this one."""
        root = self.root('set(KW_BOARD_BOOT_BOARD_ID 0x0001)\n')
        self.write('root/soc/mychip/soc.cmake', 'set(KW_SOC_BASE kwref_arm)\nset(KW_BOARD_BOOT_CHIP_ID 0x4B74)\n')
        self.write('root/boards/other/board.cmake', 'set(KW_BOARD_BASE emu_m3)\nset(KW_BOARD_BOOT_BOARD_ID 1)\n')
        self.assertIn('other has chip 0x4b74', self.missing(root, 'rule.identity.unique')['rule.identity.unique'])

    def test_in_the_tree(self):
        """Without --app the image is one of the tree. A second run looks at the new image, and an old one is not taken for it."""
        tree = litetree.copy(self.at('tree'))
        for status, text in ((0, 'DONE .*0 MISSING'), (0, '0 MISSING')):
            self.kw('-C', tree, 'port', 'check', 'ref_m3_r2', status=status, text=text)
        header = os.path.join(tree, 'soc/kwref_arm_r1/kw_soc.h')
        with open(header, 'a', encoding='utf-8') as f:
            f.write('#undef kw_soc_ipi_send\n')
        self.kw('-C', tree, 'port', 'check', 'ref_m3_r2', status=1, text='MISSING +soc.ipi_send .*kw_soc_ipi_send')
        self.kw('-C', tree, 'port', 'check', 'ref_m3', '--strict', status=1, text='PLACEHOLDER +rule.dt.placeholder')


if __name__ == '__main__':
    unittest.main()

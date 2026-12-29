#!/usr/bin/env python3
"""scripts/kw doctor: what it says and returns with tools that are missing, too old or broken."""
import json
import os
import re
import sys
import unittest

from kwtree import SmallTree, environment, kw
from tooltest import ROOT                                       # puts scripts/ in the path
                                                                # scripts/를 경로에 추가한다.
from kwcli import doctor                                        # noqa: E402

VERSIONS = {'python3': 'Python 3.12.4', 'cmake': 'cmake version 3.21.0\n\nmore 1.0', 'make': 'GNU Make 3.81', 'cc': 'cc 21.0.0',
            'arm-none-eabi-gcc': 'arm-none-eabi-gcc (13.3.Rel1) 13.3.1', 'git': 'git version 2.50.1'}


class Doctor(SmallTree):
    def setUp(self):
        super().setUp()
        for name, text in VERSIONS.items():
            self.tool(name, text)

    def tool(self, name, text, status=0):
        self.program(name, f'import sys\nassert sys.argv[1:] == ["--version"], sys.argv\nprint({text!r})\nsys.exit({status})')

    def doctor(self, *args, status=0):
        """The answer for programs; PATH holds the stand-ins only."""
        r = kw('-C', self.tree, 'doctor', '--json', *args, cwd=self.tree, env=environment(PATH=self.path('bin')))
        self.expect(r, status)
        return json.loads(r.stdout)

    def states(self, found):
        return {name: b['state'] for name, b in found['boards'].items()}

    def test_everything_there(self):
        self.tool('riscv64-unknown-elf-gcc', 'riscv64-unknown-elf-gcc 14.1.0')
        found = self.doctor('--require', 'base,riscy')
        self.assertEqual(self.states(found), dict.fromkeys(('base', 'child', 'other', 'riscy'), 'OK'))
        self.assertTrue(found['host_tests']['ok'])
        self.assertEqual(found['tools']['cmake']['version'], 'cmake version 3.21.0')
        self.assertEqual(found['tools']['cmake']['path'], self.path('bin/cmake'))
        self.assertFalse(found['tools']['ninja']['ok'])                 # no loss: make is there
            # make가 있으므로 빠지는 기능이 없다.

    def test_override_needs_packet_mailboxes(self):
        self.board('qemu_m3_c16', 'set(KW_BOARD_BASE base)\n')
        env = environment(PATH=self.path('bin'), KW_QEMU_SMP=self.path('bin/custom'))
        for ok in (False, True):
            props = 'ipi-ack=<bool>\n' + ('ipi-packet=<bool>\n' if ok else '')
            self.program('custom', f'import sys\nprint("kw-emu-m3 machine" if sys.argv[-1] == "help" else {props!r})')
            r = kw('-C', self.tree, 'doctor', '--json', '--require', 'qemu_m3_c16', cwd=self.tree, env=env)
            self.expect(r, 0 if ok else 1)
            board = json.loads(r.stdout)['boards']['qemu_m3_c16']
            self.assertEqual(board['state'], 'OK' if ok else 'RUNNER ERROR')
            if not ok:
                self.assertIn('ipi-packet', board['reason'])

    def test_no_arm_compiler(self):
        os.unlink(self.path('bin/arm-none-eabi-gcc'))
        self.assertEqual(self.states(self.doctor())['child'], 'NOT BUILT')
        self.assertIn('arm-none-eabi-gcc', self.doctor('--require', 'child', status=1)['boards']['child']['reason'])
        self.doctor('--require', 'sim')

    def test_no_riscv_compiler(self):
        self.assertEqual(self.states(self.doctor())['riscy'], 'NOT BUILT')
        self.program('clang', 'import sys\nprint("clang version 21.0.0")')          # it accepts every option
            # 모든 옵션을 받아들인다.
        self.assertEqual(self.states(self.doctor())['riscy'], 'FRONT END ONLY')
        self.doctor('--require', 'riscy', status=1)
        self.program('clang', 'import sys\nprint("clang version 21.0.0")\nsys.exit("--version" not in sys.argv)')
        self.assertEqual(self.states(self.doctor())['riscy'], 'NOT BUILT')

    def test_old_and_broken_tools(self):
        self.tool('cmake', 'cmake version 3.9.6')
        found = self.doctor(status=1)
        self.assertIn('too old: needs 3.21', found['tools']['cmake']['problem'])
        self.assertEqual(set(self.states(found).values()), {'NOT BUILT'})
        self.tool('cmake', VERSIONS['cmake'])
        self.tool('cc', 'no developer tools were found', 1)
        found = self.doctor(status=1)
        self.assertIn('does not run', found['tools']['cc']['problem'])
        self.assertEqual(found['host_tests'], {'ok': False, 'reason': 'no cc'})
        self.assertEqual(self.states(found)['base'], 'OK')

    def test_old_compiler(self):
        """The version is the one behind the brackets, in which a packager writes a number of his own."""
        name = 'arm-none-eabi-gcc'
        for text, good in ((f'{name} (GNU Arm Embedded Toolchain 9-2020-q2-update) 9.3.1 20200408 (release)', False),
                           (f'{name} (GNU Arm Embedded Toolchain 10-2020-q4-major) 10.2.1 20201103 (release)', False),
                           (f'{name} (15:10.3-2021.07-4) 10.3.1 20210621 (release)', True),
                           (f'{name} (Arm GNU Toolchain 15.3.Rel1 (Build arm-15.149)) 15.3.1 20260627', True)):
            self.tool(name, text)
            found = self.doctor()
            self.assertEqual((found['tools'][name]['ok'], self.states(found)['child']), (good, 'OK' if good else 'NOT BUILT'), text)
            if not good:
                self.assertIn('too old: needs 10.3', found['tools'][name]['problem'])

    def test_oldest_compiler_is_one_number(self):
        oldest = '{}.{}'.format(*doctor.TOOLS['arm-none-eabi-gcc'][0])
        for name, pattern in (('kw_cpu.cmake', r'set\(KW_GCC_OLDEST ([\d.]+)\)'), ('module.cmake', r'VERSION_LESS ([\d.]+)\)')):
            with open(os.path.join(ROOT, 'cmake', name), encoding='utf-8') as f:
                self.assertEqual(re.findall(pattern, f.read()), [oldest], name)

    def test_no_build_program(self):
        os.unlink(self.path('bin/make'))
        self.assertIn('ninja or make', self.doctor(status=1)['host_tests']['reason'])
        self.tool('ninja', '1.12.1')
        self.doctor()

    def test_table_for_people(self):
        r = kw('-C', self.tree, 'doctor', cwd=self.tree, env=environment(PATH=self.path('bin')))
        self.expect(r, 0)
        self.assertRegex(r.stdout, r'(?m)^cmake +3\.21\.0 +\S+/bin/cmake$')
        self.assertRegex(r.stdout, r'(?m)^ninja +not found +-$')
        self.assertRegex(r.stdout, r'(?m)^riscy +NOT BUILT: no RISC-V GCC$')
        self.assertRegex(r.stdout, r'(?m)^host tests +OK$')

    def test_unknown_board(self):
        r = kw('-C', self.tree, 'doctor', '--require', 'bass', cwd=self.tree, env=environment(PATH=self.path('bin')))
        self.expect(r, 2, r'no board "bass" \(did you mean base\?\)')


if __name__ == '__main__':
    if sys.platform == 'win32':
        sys.exit(77)
    unittest.main()

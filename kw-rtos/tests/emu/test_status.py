"""The commands version and status of real firmware on the simulator, read by the tools of the PC (scripts/kwcli/ident.py,
status.py): image diag_shell of tests/target/diag.

Usage: test_status.py diag_shell.elf devicetree_generated.json"""
import argparse
import json
import os
import sys
import unittest

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
from kwcli import ident, link, run, status                                      # noqa: E402

STEPS = 2_000_000_000                                   # a limit only: the test ends the program
                                                        # 상한일 뿐이며 테스트가 프로그램을 끝낸다.
ELF, DT = '', ''


class Status(unittest.TestCase):
    def setUp(self):
        self.device = link.CommandLink([sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwemu'), ELF, '--dt', DT, '--steps', str(STEPS),
                                        '--chip-id', str(ident.of_file(ELF).chip)])
        self.addCleanup(self.device.close)
        with open(DT, encoding='utf-8') as f:
            self.dt = json.load(f)

    def ask(self, command, kind):
        lines = ident.ask(self.device, command, lambda line: line.type == kind, 20)
        self.assertTrue(lines and lines[-1].type == kind, lines)
        return lines[-1]

    def test_status(self):
        who, file = ident.from_line(self.ask('version', 'V')), ident.of_file(ELF)
        self.assertEqual(who, file._replace(build_id=file.build_id[:8]))
        self.ask('starts', 'Z')
        self.ask('starts', 'Z')
        first = status.sample(self.device)
        self.assertEqual(first['V'], who)
        ctx = run.Context(ROOT, quiet=True)
        names = status.names_of(ctx, argparse.Namespace(elf=[ELF], emu=None), who)
        r = status.Report(ctx, first, names).result()
        self.assertEqual(r['counters'], {'starts_asked (main.c)': 2})
        self.assertIn('bytes_taken (main.c)', names.counters.values())
        self.assertEqual(len(r['cores']), first['up']['cores'])
        self.assertEqual([t['state'] for t in r['threads'] if t['name'] == 'shell'], ['running'])
        for t in r['threads']:
            self.assertTrue(0 < t['stack_used'] < t['stack_size'], t)
        self.assertEqual((r['boot']['reset'], r['boot']['chip'], r['up']['faults']), ('power', who.chip, 0))
        self.assertTrue(r['devices'])
        for d in r['devices']:
            self.assertEqual((d['state'], d['error']), ('ready', None))
            self.assertNotIn('device ', d['name'])          # every one has the name of its label
                                                            # 각각 레이블과 이름이 같다.
        # Loads: while this shell sleeps in between, the cores have nothing to do.
        # 부하를 본다. 셸이 중간에 잠든 동안 코어는 할 일이 없다.
        end = self.device.now() + 1
        while self.device.now() < end:
            self.device.read(0.2)
        second = status.sample(self.device)
        cores, threads = status.loads(second, first)
        self.assertEqual(set(cores), {c['core'] for c in second['core']})
        self.assertTrue(all(0 <= x <= 1 for x in [*cores.values(), *threads.values()]), (cores, threads))
        print('\n' + status.Report(ctx, second, names, first).text(), file=sys.stderr)


if __name__ == '__main__':
    ELF, DT = map(os.path.abspath, sys.argv[1:3])
    unittest.main(argv=sys.argv[:1])

"""The log of real firmware on the simulator, read by scripts/kw log and scripts/kwcli/logdec.py: image diag_log of
tests/target/diag.

Usage: test_log.py diag_log.elf devicetree_generated.json"""
import argparse
import json
import os
import re
import shlex
import subprocess
import sys
import unittest

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
from kwcli import ident, link, logdec, run, status, tables                      # noqa: E402
import kwelf                                                                    # noqa: E402

ROUNDS = 3
WORDS = (b'walrus', b'marmot', b'pangolin', b'quokka')                          # one of each text
    # 각 텍스트가 하나씩 있다.
ELF, DT = '', ''


def runner(*options):
    return [sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwemu'), ELF, '--dt', DT, *map(str, options)]


def expected(cores):
    found = ['err pangolin before the console, 0000BEEF'] + ['dbg quokka'] * cores
    for core in range(cores):
        for i in range(ROUNDS):
            found += [f'inf walrus in a thread of core {core}, round {i - 1}', f'wrn marmot in a handler of core {core}, round {i}']
    return sorted(found)


def split(entries):
    """[the entries of each start]"""
    runs = []
    for e in entries:
        if 'start' in e:
            runs.append([])
        runs[-1].append(e)
    return runs


class Log(unittest.TestCase):
    def setUp(self):
        with open(DT, encoding='utf-8') as f:
            self.cores = len({m for m in re.findall(r'cpu@([0-9a-f]+)', f.read())}) or 1

    def check(self, records):
        """The records of one start, its marker first."""
        self.assertEqual(records[0]['start'], ident.of_file(ELF).build_id[:4].hex())
        self.assertEqual(sorted(f'{e["level"]} {e["text"]}' for e in records[1:]), expected(self.cores))
        for e in records[1:]:
            if e['level'] in ('inf', 'wrn'):
                self.assertIn(f'core {e["core"]},', e['text'])          # the core of the record is the one that says so
                    # 레코드에 기록된 코어가 해당 메시지를 출력한 코어다.
        return records

    def test_text_is_not_in_the_image(self):
        with open(ELF[:-4] + '.bin', 'rb') as f:
            image = f.read()
        elf = kwelf.Elf(ELF)
        texts = b''.join(elf.contents(s) for s in elf.sections if s.name == logdec.SECTION)
        for word in WORDS:
            self.assertNotIn(word, image)
            self.assertIn(word, texts)

    def test_command(self):
        r = subprocess.run([sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kw'), 'log', '--cmd',
                            shlex.join(runner('--steps', 40_000_000)), '--elf', ELF, '--json'], capture_output=True, text=True, timeout=300)
        self.assertEqual(r.returncode, 0, r.stderr[-1000:])
        entries = [json.loads(line) for line in r.stdout.splitlines()]
        records, = split(entries)
        self.check(records)
        self.assertEqual(records[0]['reset'], 'power')
        self.assertTrue(all(0 <= e['time'] < 10 for e in records[1:]))

    def test_warm_reset_and_counters(self):
        """The command log shows the run before the reset and this one; the counters have the names of their variables."""
        words = {n: name.lower() for n, (name, _) in tables.read(ROOT, 'reset').items()}
        with link.CommandLink(runner('--steps', 2_000_000_000, '--warm-resets', 1, '--chip-id', ident.of_file(ELF).chip)) as device:
            decoder, damage = logdec.Decoder([ELF], words, print), []
            live = logdec.entries(device, decoder, damage=damage)
            first = [next(live) for _ in range(1 + len(expected(self.cores)))]
            self.check(first)
            device.write(b'reset\r')
            second = [next(live) for _ in range(1 + len(expected(self.cores)))]
            self.check(second)
            old = logdec.entries(device, decoder, history=True, damage=damage)
            kept = split([next(old) for _ in range(2 * len(first))])
            self.assertEqual(len(kept), 2)
            for before, now in zip((first, second), kept):
                self.assertTrue(all(e['history'] for e in now))
                self.assertEqual([(e.get('text'), e.get('ticks')) for e in now], [(e.get('text'), e.get('ticks')) for e in self.check(before)])
            self.assertEqual((first[0]['reset'], second[0]['reset'], damage), ('power', 'software', []))
            s = status.sample(device)
            names = status.names_of(run.Context(ROOT, quiet=True), argparse.Namespace(elf=[ELF], emu=None), s['V'])
            self.assertEqual(status.Report(run.Context(ROOT, quiet=True), s, names).result()['counters'],
                             {'handler_records (log_main.c)': ROUNDS, 'thread_records (log_main.c)': ROUNDS})


if __name__ == '__main__':
    ELF, DT = map(os.path.abspath, sys.argv[1:3])
    unittest.main(argv=sys.argv[:1])

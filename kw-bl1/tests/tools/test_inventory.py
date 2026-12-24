"""No test case gets lost.

usage: test_inventory.py CTEST BUILD_DIR host|target [HOST_CASES...]

tests/check-inventory.tsv lists the test cases this project had when the list was made; a change of the project may add cases,
rename them (tests/check-inventory.renames) and never drop one.  A line is: kind, place, name, how many.

ctest      a test of a build; place: host = build of the build machine, target = build for a Cortex-M0
unittest   a method of a Python test; place: its file
case       a case of a host test program; place: program/test.  The numbers in a name are written as #, and "how many" cases
           with this name ran.  HOST_CASES are the files that the programs wrote with --cases
wait       a wait that test_waits.py measures; place: the board.  test_waits.py compares these lines itself

A line of the renames is: kind, old, new.  Old and new are "place<blank>name", or a place alone, which moves everything in it.
"""
import ast
import collections
import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, HERE)
from command import run                                         # noqa: E402


def table(name):
    with open(os.path.join(ROOT, 'tests', name)) as f:
        return [line.rstrip('\n').split('\t') for line in f if line.strip() and not line.startswith('#')]


def inventory():
    """{(kind, place, name): how many}, with today's names."""
    moved = {(kind, old): new for kind, old, new in table('check-inventory.renames')}
    out = {}
    for kind, place, name, count in table('check-inventory.tsv'):
        new = moved.get((kind, place + ' ' + name))
        if new:
            place, name = new.split(' ', 1)
        else:
            place = moved.get((kind, place), place)
        out[kind, place, name] = int(count)
    return out


def host_cases(paths):
    """{(program/test, name): how many} from the files written with --cases."""
    found = collections.Counter()
    for path in paths:
        program = os.path.splitext(os.path.basename(path))[0]
        with open(path) as f:
            for line in f:
                test, name = line.rstrip('\n').split('\t', 1)
                found[program + '/' + test, re.sub(r'\d+', '#', name)] += 1
    return found


class Inventory(unittest.TestCase):
    def expect(self, kind, found, places=None):
        """found: {(place, name): how many}"""
        wanted = {(p, n): c for (k, p, n), c in inventory().items() if k == kind and (places is None or p in places)}
        self.assertTrue(wanted)
        lost = ['%s: %s (%d of %d)' % (p, n, found.get((p, n), 0), c) for (p, n), c in wanted.items() if found.get((p, n), 0) < c]
        self.assertEqual(lost, [], '%d of %d lost' % (len(lost), len(wanted)))

    def test_ctest(self):
        text = run([CTEST, '-N'], cwd=BUILD)[1]
        self.expect('ctest', {(KIND, n): 1 for n in re.findall(r'Test +#\d+: (\S+)', text)}, [KIND])

    def test_methods(self):
        found = {}
        for place in {p for k, p, _ in inventory() if k == 'unittest'}:
            with open(os.path.join(ROOT, place)) as f:
                for c in ast.parse(f.read()).body:
                    for m in c.body if isinstance(c, ast.ClassDef) else ():
                        found[place, '%s.%s' % (c.name, getattr(m, 'name', ''))] = 1
        self.expect('unittest', found)

    def test_host_cases(self):
        if not CASES:
            self.skipTest('the host programs run in the build of the build machine')
        self.expect('case', host_cases(CASES))


if __name__ == '__main__':
    CTEST, BUILD, KIND = sys.argv[1:4]
    CASES = sys.argv[4:]
    del sys.argv[1:]
    unittest.main()

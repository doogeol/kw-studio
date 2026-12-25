#!/usr/bin/env python3
"""The storage guards without one of their layers (include/kw/guard.h, tests/harness/kw_sweep.h).

Every layer has a negative control: a build of a test that lacks this layer (KW_GUARD_MUT). It is right only if the test notices the
loss and if nothing forbidden reaches the device all the same, because another layer stops it. A test without all layers of a path has
to see something arrive: otherwise its judges are blind. The controls are areas of the host tests; this program holds them against the
list of layers, and runs them on request.

    guard_mutants.py BUILD              exit status 0 if every layer has a control
    guard_mutants.py BUILD --run        also builds and runs them, one after the other, with the tests that they are made of and the
                                        planted defects of kw/span.h, and prints what became of each layer
    guard_mutants.py BUILD --run LAYER  the controls of one layer only, as in kw/guard.h: NOR_L4

BUILD is the build tree of the preset host. Standard library only."""
import argparse
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def layers(text):
    """The names of enum kw_guard_layer, without the last one, which is their number."""
    text = re.sub(r'/\*.*?\*/', '', text, flags=re.S)
    body = re.search(r'enum kw_guard_layer \{(.*?)\}', text, re.S)
    names = re.findall(r'\bKW_GUARD_(\w+)', body[1]) if body else []
    if not names or names[-1] != 'LAYERS':
        raise SystemExit('guard_mutants: error: no enum kw_guard_layer that ends with KW_GUARD_LAYERS in include/kw/guard.h')
    return names[:-1]


def controls(tests, names):
    """({layer: [test]}, [test without all layers of a path])"""
    of, blind = {n: [] for n in names}, []
    for test in tests:
        area = test.split('.')[0]
        fits = [n for n in names if area.endswith(f'_no_{n.lower()}_control')]
        if area.endswith('_blind_control'):
            blind.append(test)
        elif fits:
            of[max(fits, key=len)].append(test)
    return of, blind


def test_names(build):
    r = subprocess.run(['ctest', '--test-dir', build, '--show-only=json-v1'], capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f'guard_mutants: error: {build} is no configured build tree of the host tests:\n{r.stderr}')
    return [t['name'] for t in json.loads(r.stdout)['tests']]


def run(build, tests):
    """{test: passed}"""
    targets = ['t_' + re.sub(r'[.-]', '_', t) for t in tests]
    subprocess.run(['cmake', '--build', build, '-j', os.environ.get('CMAKE_BUILD_PARALLEL_LEVEL', '2'), '--target', *targets], check=True)
    r = subprocess.run(['ctest', '--test-dir', build, '-j', '1', '--output-on-failure',
                        '-R', '^(' + '|'.join(re.escape(t) for t in tests) + ')$'], capture_output=True, text=True)
    result = {m[1]: m[2] == 'Passed' for m in re.finditer(r'Test +#\d+: (\S+) \.*[* ]*(\w+)', r.stdout)}
    if not all(result.get(t) for t in tests):
        print(r.stdout)
    return {t: result.get(t, False) for t in tests}


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('build')
    p.add_argument('--run', nargs='?', const='', metavar='LAYER')
    a = p.parse_args()
    with open(os.path.join(ROOT, 'include', 'kw', 'guard.h'), encoding='utf-8') as f:
        names = layers(f.read())
    tests = test_names(a.build)
    of, blind = controls(tests, names)
    bad = [f'layer {n} has no control: nobody would notice its loss (kw_guard_controls() in tests/harness/guard_controls.inc)'
           for n in names if not of[n]]
    if not blind:
        bad.append('there is no control without a whole path: the judges may be blind')
    if a.run is not None and not bad:
        if a.run and a.run not in names:
            raise SystemExit(f'guard_mutants: error: no layer {a.run}; there are: {" ".join(names)}')
        wanted = of[a.run] if a.run else sorted({t for ts in of.values() for t in ts} | set(blind))
        whole = {re.sub(r'_(no_[a-z0-9_]+|blind)_control(?=[.])', '', t) for t in wanted} & set(tests)
        spans = [] if a.run else [t for t in tests if re.match(r'span(_\d+_control)?[.]', t)]
        result = run(a.build, [*sorted(whole), *wanted, *spans])
        for n in names if not a.run else [a.run]:
            print(f'{n:14}', ' '.join(t.split('.')[0] + ('' if result[t] else ' FAILED') for t in of[n]))
        bad += [f'{t} failed: the test does not notice, or something forbidden got through' for t, ok in result.items() if not ok]
    for line in bad:
        print(f'guard_mutants: error: {line}', file=sys.stderr)
    print(f'guard_mutants: {len(names)} layers, {sum(map(len, of.values()))} controls, {len(blind)} without a whole path')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())

"""Differential C tests.

Every program in ctests/ is built for Cortex-M0 at -O0, -Os and -O2 and run in the simulator; its output and
exit code must be byte-identical to those of the same source built for and run on the host.  The host is
the oracle for C semantics: a difference is a simulator bug (or undefined behaviour in the test).  A few
programs run once more in the configurations that take other paths through the simulator.
"""
import glob
import os
from concurrent.futures import ThreadPoolExecutor

import harness

LEVELS = ('-O0', '-Os', '-O2')
CONFIGURATIONS = {"unprivileged": {'unprivileged': True, 'control': 1}, "cycle-weighted": {'schedule': 'cycles'},
                  "in a machine with two cores": {'ncores': 2}}
SMALL = ('t_fmt', 't_shift', 't_struct')


def run(out, quick):
    group = harness.Group("C programs vs host")
    defines = ('-DQUICK=1',) if quick else ()
    sources = sorted(glob.glob(os.path.join(harness.HERE, 'ctests', '*.c')))
    names = [os.path.splitext(os.path.basename(source))[0] for source in sources]
    with ThreadPoolExecutor(harness.threads) as pool:
        hosts = [pool.submit(harness.build_host, out, name, source, '-O1', defines)
                 for name, source in zip(names, sources)]
        elfs = [[pool.submit(harness.build_arm, out, name, source, level, defines) for level in LEVELS]
                for name, source in zip(names, sources)]
        expected = [pool.submit(harness.run_host, host.result()) for host in hosts]
    total = 0
    for name, builds, host in zip(names, elfs, expected):
        want_output, want_status = host.result()
        group.check(want_output, f"{name}: the host build prints something")
        runs = [(level, build.result(), {}) for level, build in zip(LEVELS, builds)]
        if name in SMALL:
            runs += [(f"-Os, {what}", builds[1].result(), options) for what, options in CONFIGURATIONS.items()]
        for what, elf, options in runs:
            output, status, reason, steps = harness.run_arm(elf, **options)
            total += steps
            if reason != 'exit':
                group.check(False, f"{name} {what}: the run ended with {reason}")
            elif output != want_output:
                group.check(False, f"{name} {what}: output differs, {harness.first_difference(output, want_output)}")
            else:
                group.equal(status & 0xFF, want_status, f"{name} {what}: exit status")
    group.note(f"{total / 1e6:.1f} M instructions simulated")
    return [group]

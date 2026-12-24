"""Random differential fuzzing: generated C functions (fuzzgen.py), Cortex-M0 in the simulator vs the host.

Each generated file holds 20 functions and prints one checksum line per function.  The host builds at -O0
and -O2 must agree with each other (this guards the generator against undefined behaviour); then every
function must give the same checksum in the simulator at -O0, -Os and -O2.
"""
import os
from concurrent.futures import ThreadPoolExecutor

import fuzzgen
import harness

PER_FILE = 20
LEVELS = ('-O0', '-Os', '-O2')


def checksums(output):
    return dict(line.split('=') for line in output.decode('ascii', 'replace').split('\n') if '=' in line)


def run(out, quick, functions=None, seed=1):
    total = functions or (100 if quick else 320)
    group = harness.Group("random C functions vs host")
    files = []
    for first in range(0, total, PER_FILE):
        name = f"fuzz_{seed}_{first // PER_FILE}"
        text, names = fuzzgen.generate(seed * 1000 + first // PER_FILE, first, min(PER_FILE, total - first))
        files.append((name, harness.write_if_changed(os.path.join(out, name + ".c"), text), names))
    with ThreadPoolExecutor(harness.threads) as pool:
        hosts = [[pool.submit(harness.build_host, out, name, source, level) for level in ('-O0', '-O2')]
                 for name, source, _ in files]
        elfs = [[pool.submit(harness.build_arm, out, name, source, level) for level in LEVELS]
                for name, source, _ in files]
        outputs = [[pool.submit(harness.run_host, host.result()) for host in pair] for pair in hosts]
    instructions = 0
    for (name, _, names), builds, pair in zip(files, elfs, outputs):
        (plain, _), (optimised, _) = (result.result() for result in pair)
        want = checksums(plain)
        if not group.check(plain == optimised and list(want) == names,
                           f"{name}: the host builds at -O0 and -O2 agree (if not, the generator made undefined behaviour)"):
            continue
        for level, build in zip(LEVELS, builds):
            output, _, reason, steps = harness.run_arm(build.result())
            instructions += steps
            if reason != 'exit':
                group.check(False, f"{name} {level}: the run ended with {reason}")
                continue
            got = checksums(output)
            for function in names:
                group.equal(got.get(function), want[function], f"{name} {level}: checksum of {function}")
    group.note(f"{total} functions, generator seed {seed}, {instructions / 1e6:.1f} M instructions simulated")
    return [group]

#!/usr/bin/env python3
"""The proof of the ARMv7-M (Cortex-M3) core of kwemu.

usage: run.py [--out DIR] [--quick] [--seed S] [-k NAME] [--cpu SECONDS]

Prints one line per group and 'v7m: N checks, M failures'; exits non-zero on a failure, or if nothing was checked.  One
process, one compiler at a time.  The run ends by itself after --cpu seconds of processor time or with too much memory,
so that a core that never comes to an end cannot hold the computer.
Exit status: 0 good, 1 bad, 77 a compiler is missing.
"""
import argparse
import importlib
import os
import resource
import shutil
import sys
import threading
import time
import traceback

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from v7m.world import harness  # noqa: E402

MODULES = ('test_cases', 'test_encodings', 'test_programs', 'test_asm', 'test_faults', 'test_returns', 'test_priority', 'test_mpu',
           'test_exclusive', 'test_compiled')
SHOWN = 8                                           # failures printed per group
                                                    # 그룹별로 출력할 실패 건수
MEMORY_LIMIT = 2 << 30


def watch():
    unit = 1 if sys.platform == 'darwin' else 1024  # of ru_maxrss
                                                    # ru_maxrss의 값
    while True:
        time.sleep(1)
        if resource.getrusage(resource.RUSAGE_SELF).ru_maxrss * unit > MEMORY_LIMIT:
            print("v7m: more than 2 GB of memory; the run is ended", file=sys.stderr, flush=True)
            os._exit(1)


def cpu_time():
    own, children = resource.getrusage(resource.RUSAGE_SELF), resource.getrusage(resource.RUSAGE_CHILDREN)
    return own.ru_utime + own.ru_stime + children.ru_utime + children.ru_stime


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--out', default=os.path.join(harness.ROOT, 'build', 'emu-v7m'), help="directory for build products")
    parser.add_argument('--quick', action='store_true', help="a selection for every build; under 20 seconds")
    parser.add_argument('--seed', type=int, default=1, help="of the random cases, programs and functions")
    parser.add_argument('-k', dest='only', default='', metavar='NAME', help="only modules whose name contains NAME")
    parser.add_argument('--cpu', type=int, default=900, metavar='SECONDS', help="limit of processor time")
    args = parser.parse_args()
    for compiler in harness.ARM_CC, harness.HOST_CC:
        if not shutil.which(compiler):
            print(f"v7m: skipped, {compiler} is missing")
            return 77
    resource.setrlimit(resource.RLIMIT_CPU, (args.cpu, args.cpu + 5))
    threading.Thread(target=watch, daemon=True).start()
    checks = failures = 0
    for name in (name for name in MODULES if args.only in name):
        started = cpu_time()
        try:
            groups = importlib.import_module(f'v7m.{name}').run(os.path.join(os.path.abspath(args.out), name), args.quick, args.seed)
        except Exception:
            groups = [harness.Group(name)]
            groups[0].check(False, traceback.format_exc())
        for group in groups:
            for text in group.failed()[:SHOWN]:
                print(f"  FAIL [{group.name}] {text}")
            if len(group.failed()) > SHOWN:
                print(f"  ... and {len(group.failed()) - SHOWN} more")
            print(f"{group.name + ':':<44}{group.checks:8} checks, {group.failures} failures; {'; '.join(group.notes)}", flush=True)
            checks, failures = checks + group.checks, failures + group.failures
        print(f"    {name}: {cpu_time() - started:.1f} s of processor time", flush=True)
    print(f"v7m: {checks} checks, {failures} failures")
    return 1 if failures or not checks else 0


if __name__ == '__main__':
    sys.exit(main())

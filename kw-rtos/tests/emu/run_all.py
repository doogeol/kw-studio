#!/usr/bin/env python3
"""Build and run the whole self-validation suite of the kwemu simulator.

usage: run_all.py [--out DIR] [--quick] [--fuzz N] [--seed S] [-k NAME] [-j N]

Prints one line per test group and a final 'kwemu: N checks, M failures'; exits non-zero on any failure,
and if there was nothing to check.  A test module that crashes counts as a failure.  Modules that cannot run on
this computer are no failure; the last line names them.  The modules run in parallel, each with a directory of
its own below DIR; what measures time runs alone at the end.  Two runs at the same time need different DIRs.
A worker ends when its parent is gone or when it uses too much memory.
"""
import argparse
import importlib
import os
import resource
import sys
import threading
import time
import traceback
from concurrent.futures import ProcessPoolExecutor

import harness

MODULES = ('test_insn', 'test_reference', 'test_exc', 'test_smp', 'test_cache', 'test_m0plus', 'test_api', 'test_cdiff',
           'test_fuzz', 'test_v7m_core',
           'review_insn.test_manual', 'review_insn.test_onestep', 'review_insn.test_programs', 'review_insn.test_hostflags',
           'review_insn.test_cycles', 'review_insn.test_newlib',
           'review_exc.directed', 'review_exc.exc_model', 'review_exc.timed_model', 'review_exc.mpu_model',
           'review_exc.minikernel',
           'review_sys.test_locks', 'review_sys.test_order', 'review_sys.test_decode_cache', 'review_sys.test_memmap',
           'review_sys.test_user')
TIMED = ('review_sys.perf_sys',)
SHOWN = 20                                          # failures printed per group
                                                    # 그룹별로 출력할 실패 건수
MEMORY_LIMIT = 2 << 30                              # bytes per worker; the largest module needs a small part of it
                                                    # 작업자당 바이트 수다. 가장 큰 모듈도 이 중 일부만 쓴다.


def guard(threads):
    """Runs in every worker: a test that never ends must not outlive the run or fill the memory of the machine.
    `threads`: how many compilers and host programs one module may run at the same time."""
    harness.threads = threads
    parent = os.getppid()
    unit = 1 if sys.platform == 'darwin' else 1024  # of ru_maxrss
                                                    # ru_maxrss의 값

    def watch():
        while True:
            time.sleep(1)
            if os.getppid() != parent:
                os._exit(1)
            if resource.getrusage(resource.RUSAGE_SELF).ru_maxrss * unit > MEMORY_LIMIT:
                print(f"kwemu: a worker uses more than {MEMORY_LIMIT >> 20} MB; it is ended", file=sys.stderr, flush=True)
                os._exit(1)

    threading.Thread(target=watch, daemon=True).start()


def run_module(name, out, quick, options):
    """The finished groups of one test module; an exception (a failed build, a bug in a test) is a failure."""
    try:
        os.makedirs(out, exist_ok=True)
        return importlib.import_module(name).run(out, quick, **options)
    except Exception:
        crashed = harness.Group(name)
        crashed.check(False, traceback.format_exc())
        return [crashed]


def show(group):
    for text in group.failed()[:SHOWN]:
        print(f"  FAIL [{group.name}] {text}")
    if len(group.failed()) > SHOWN:
        print(f"  ... and {len(group.failed()) - SHOWN} more")
    skipped = f", SKIPPED: {group.skipped}" if group.skipped else ""
    print(f"{group.name + ':':<60}{group.checks:8} checks, {group.failures} failures{skipped}", flush=True)
    for note in group.notes:
        print(f"    {note}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--out', default=harness.DEFAULT_OUT, help="directory for build products")
    parser.add_argument('--quick', action='store_true', help="smaller workloads; finishes in under a minute")
    parser.add_argument('--fuzz', type=int, default=None, metavar='N', help="number of random C functions")
    parser.add_argument('--seed', type=int, default=1, help="seed of the random C functions and random instructions")
    parser.add_argument('-k', dest='only', default='', metavar='NAME', help="run only modules whose name contains NAME")
    parser.add_argument('-j', dest='jobs', type=int, default=min(4, os.cpu_count() or 1), metavar='N',
                        help="number of parallel processes (default: at most 4)")
    args = parser.parse_args()
    out, started, checks, failures, skipped = os.path.abspath(args.out), time.perf_counter(), 0, 0, []
    names = [name for name in MODULES + TIMED if args.only in name]

    def arguments(name):
        options = {'seed': args.seed} if name in ('test_fuzz', 'test_v7m_core') or name.startswith('review_insn') else {}
        if name == 'test_fuzz':
            options['functions'] = args.fuzz
        return name, os.path.join(out, name), args.quick, options

    with ProcessPoolExecutor(args.jobs, initializer=guard, initargs=(max(1, args.jobs // 2),)) as pool:
        futures = {name: pool.submit(run_module, *arguments(name)) for name in names if name not in TIMED}
        for name in names:                          # in this order: all others are done when the timed module starts
                                                    # 시간을 재는 모듈이 시작되기 전에 나머지가 모두 끝나도록 이 순서로 실행한다.
            for group in futures[name].result() if name in futures else run_module(*arguments(name)):
                show(group)
                checks += group.checks
                failures += group.failures
                if group.skipped and name not in skipped:
                    skipped.append(name)
    print(f"    total time: {time.perf_counter() - started:.0f} s")
    print(f"kwemu: {checks} checks, {failures} failures" +
          (f", {len(skipped)} module(s) SKIPPED: {', '.join(skipped)}" if skipped else ""))
    return 1 if failures or not checks else 0


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""Do the 16 cores of QEMU find what a lock between cores must not lack? Each row plants one defect in arch/common, links
smp_stress_swlock again and runs it in mode=mt. First run an unchanged control with the same owner monitor. Each mutant
must report a collision in both its exit code and the matching per-CPU word. A time-out is not evidence of a collision.

  planted_smp.py BUILD-TREE COMPILER [deadline|atomic]

With deadline, relink a temporary copy with the former empty-FIFO counting bug.
With atomic, drop one increment on the final secondary and check the failed self-test.
Check exact counters and exit codes. A setup failure is never a successful detection.

A run is not like another, so a defect may hide in one: a row gets up to ten runs. Nothing in the build tree changes.
Exit status: 0 every defect was noticed, 1 one was not, 2 a row does not fit the source any more."""
import os
import shutil
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import planted                                                                  # noqa: E402
import run_qemu_smp                                                             # noqa: E402

RUNS = 10
IMAGE, LOCK = 'smp_stress_swlock', 'arch/common/kw_swlock.c'
# what is wrong, image, file, text, text in its place, unused
# 잘못된 점, 이미지, 파일, 원문, 대체문 순이다. 마지막 항목은 쓰지 않는다.
DEFECTS = [
    ('no barrier between the own flag and the look at the others', IMAGE, LOCK,
     'kw_smp_mb();                                    /* (a) my flag', 'kw_barrier();                                   /* (a) my flag', None),
    ('a core does not look at those with a lower number', IMAGE, LOCK, 'if (swl_flag[j]) { ', 'if (0) { ', None),
    ('a core does not wait for those with a higher number', IMAGE, LOCK,
     'while (swl_flag[j])                         /* a higher', 'while (0)                                   /* a higher', None),
]


def deadline(tree, compiler, qemu):
    row = ('an empty queue retains the batch count', 'smp_deadline', 'kernel/kw_smp.c',
           'if (i < WAKE_BATCH || !(kw_ipi_hw_status() & KW_IPI_HAS_WAKE))', 'if (i < WAKE_BATCH)', None)
    options = {'mode': 'icount', 'limit': '20',
               'expect': 'before[4]:3,expired[4]:1,submitted:22,delivered:21,stale:1'}
    return check_icount(tree, compiler, qemu, row, options, 'pressure bug')


def atomic(tree, compiler, qemu):
    # Lose just one increment on CPU 15. Require all prior rounds and both completion bits.
    # 15번 코어에서 증가 한 건만 누락한다. 이전 검사 14회와 두 코어의 완료 표시도 확인한다.
    row = ('one lost increment', 'smp_app_native', 'arch/common/kw_smp_start.c',
           '(void)kw_atomic_add(&st_word, 1u);',
           '(void)kw_atomic_add(&st_word, (my_bit == 2u && !i && round == 14u) ? 0u : 1u);', None)
    options = {'mode': 'icount', 'limit': '30', 'exit': '0xf005',
               'expect': 'st_rounds:14,st_ready:3,st_done:3,st_word:8191,started:0,stage:0,lines_seen:0'}
    return check_icount(tree, compiler, qemu, row, options, row[0])


def check_icount(tree, compiler, qemu, row, options, label):
    with tempfile.TemporaryDirectory(prefix='kwplant-') as out:
        image = run_qemu_smp.Image(planted.plant(tree, compiler, row, False, out))
        stub = run_qemu_smp.make_stub(out)
        for shift in (0, 3, 4):
            argv = run_qemu_smp.command(qemu, image, stub, options, shift)
            with tempfile.TemporaryDirectory(dir=out) as place:
                result = run_qemu_smp.machine_run(argv, place, image.facts['KW_DT_DATA_RAM_BASE'],
                                                  image.facts['KW_DT_DATA_RAM_SIZE'], options)
            wrong, seen = run_qemu_smp.judge(image, options, *result)
            print(f'planted {label}, shift {shift}: {seen}')
            if wrong:
                print(*wrong, sep='\\n', file=sys.stderr)
                return 1
    return 0


def lock_witness(image, why, ram):
    """Return only a collision reported by the firmware and confirmed by the corresponding CPU's word."""
    if why not in (0, 0xF061, 0xF062):
        raise ValueError(why if isinstance(why, str) else f'unexpected exit code {why:#x}')
    name = 'observed_owner'
    at = image.elf.symbol(name)
    cpus = image.options['NUM_CORES']
    start = -1 if at is None else at - image.facts['KW_DT_DATA_RAM_BASE']
    if start < 0 or image.elf.sizes.get(name) != 4 * cpus or len(ram) < start + 4 * cpus:
        raise ValueError('missing per-CPU owner records')
    words = struct.unpack_from(f'<{cpus}I', ram, start)
    if why == 0 and not any(words):
        return None
    for cpu, word in enumerate(words):
        phase, owner = divmod(word, 256)
        if phase in (1, 2) and why == 0xF060 + phase and owner <= cpus and owner != cpu + 1 and (phase == 2 or owner):
            state = f'CPU {owner - 1}' if owner else 'free'
            step = 'entry' if phase == 1 else 'release'
            return f'exit {why:#x}, CPU {cpu} at {step}, observed owner {state}'
    raise ValueError(f'exit {why:#x} without a matching collision: {words}')


def check_locks(tree, compiler, qemu):
    # Use the same monitor and the same run limit for the control and the mutants.
    # 같은 관찰 코드와 실행 한도로 정상 이미지와 결함 이미지를 비교한다.
    marker = '#include "kw_guard.h"'
    control = ('unchanged lock', IMAGE, LOCK, marker, marker, None)
    wrapper = os.path.join(planted.ROOT, 'tests', 'target', 'qemu_smp', 'watch_swlock.c')
    options = {'limit': '300'}
    for row in (control, *DEFECTS):
        with tempfile.TemporaryDirectory(prefix='kwplant-') as out:
            elf = planted.plant(tree, compiler, row, False, out, wrapper=wrapper)
            image = run_qemu_smp.Image(elf)
            argv = run_qemu_smp.command(qemu, image, run_qemu_smp.make_stub(out), options, 0)
            for turn in range(1, RUNS + 1):
                with tempfile.TemporaryDirectory(dir=out) as place:
                    why, text, ram = run_qemu_smp.machine_run(argv, place, image.facts['KW_DT_DATA_RAM_BASE'],
                                                              image.facts['KW_DT_DATA_RAM_SIZE'], options)
                try:
                    report = lock_witness(image, why, ram)
                except ValueError as error:
                    print(f'{row[0]}: {error}', file=sys.stderr)
                    return 1
                if row is control:
                    expect = {'expect': 'meet_mask:0xffff,spin_count:+,atomic_count:+,torn:0'}
                    wrong, seen = run_qemu_smp.judge(image, expect, why, text, ram)
                    print(f'{row[0]}: {seen}', flush=True)
                    if wrong:
                        print(*wrong, sep='\n', file=sys.stderr)
                        return 1
                    break
                if report is not None:
                    print(f'noticed {row[0]}: {report}, run {turn}', flush=True)
                    break
            else:
                print(f'MISSED {row[0]} after {RUNS} runs', file=sys.stderr)
                return 1
    return 0


def main(args):
    cases = {'deadline': deadline, 'atomic': atomic}
    if len(args) != 2 and not (len(args) == 3 and args[2] in cases):
        print(__doc__)
        return 2
    tree, compiler = os.path.abspath(args[0]), shutil.which(args[1])
    qemu = run_qemu_smp.find_qemu()
    os.environ['KW_ARM_GCC'] = compiler
    if len(args) == 3:
        return cases[args[2]](tree, compiler, qemu)
    return check_locks(tree, compiler, qemu)


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

"""Machine code from other people - libgcc soft-float, newlib - in the simulator, against the libraries of the host."""
import os

from .world import Report, harness

HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.join(HERE, 't_newlib.c')


def run(out, quick, seed=1):
    report, instructions = Report("libgcc soft-float and newlib against the host"), 0
    host = os.path.join(out, 't_newlib.host')
    harness.tool(harness.HOST_CC, '-std=gnu11', '-O1', '-fwrapv', '-ffp-contract=off', '-o', host, SOURCE, '-lm')
    want, status = harness.run_host(host)
    assert status == 0 and want.endswith(b'done\n')
    for level in ('-O2',) if quick else ('-O0', '-Os', '-O2'):
        elf = os.path.join(out, f't_newlib{level}.elf')
        harness.tool(harness.ARM_CC, *harness.CPU_FLAGS, '-std=gnu11', level, '-fwrapv', '-ffunction-sections', '-Wl,--gc-sections',
                     '-nostartfiles', f"-Wl,-T,{os.path.join(harness.CRT, 'link.ld')}", '-o', elf,
                     os.path.join(harness.CRT, 'start.S'), SOURCE, '-lc', '-lm', '-lgcc')
        got, code, reason, steps = harness.run_arm(elf)
        instructions += steps
        report.checks += len(want.splitlines())
        if got != want or code != 0 or reason != 'exit':
            wrong = sum(g != w for g, w in zip(got.splitlines(), want.splitlines()))
            report.mismatch(f"t_newlib {level}", f"exit code {code}, {reason}, {wrong} lines differ, {harness.first_difference(got, want)}")
    report.note(f"{instructions / 1e6:.1f} M instructions simulated")
    return [report]

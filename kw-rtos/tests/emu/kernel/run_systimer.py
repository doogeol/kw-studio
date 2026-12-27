#!/usr/bin/env python3
"""Runs tests/target/kernel/systimer.c, whose time comes from a timer device, and measures its handler stack.

  run_systimer.py STUB FIRMWARE [--schedule lockstep|cycles] [--seed N] [--cpu NAME] [--measure]

The device is the C model of tests/models (kwsim.py); a compiler of the host builds it.

What the handler stack needs: the most bytes that were in use at any instruction, plus one level of device lines that
could come on top at that very point: a frame of the CPU with a pad word and LINE bytes, the limit of run_stack.py. That sum
with MARGIN bytes to spare is what IRQ_STACK_BASE of drivers/core/kw_irq.c has to cover for an image whose time comes from a
device. --measure prints it only.

Exit status: 0 the firmware ended with exit code 0, no rule of the model was broken and the stack rule covers the mark;
1 not; 77 no compiler of the host."""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

import kwrun
from kwrun import EmuError, Board, Image, verdict
from kwsim import KwSim

ROOT = os.path.join(kwrun.HERE, '..', '..', '..')
LINE, FRAME, PAD, MARGIN = 184, 32, 4, 64
GAP = 64                                        # steps between two looks of the model at the time
                                                # 모델이 시간을 다시 확인할 때까지의 단계 수


def rule():
    """IRQ_STACK_BASE for an image with a system timer."""
    with open(os.path.join(ROOT, 'drivers', 'core', 'kw_irq.c'), encoding='utf-8') as f:
        return int(re.search(r'#ifdef KW_DT_SYSTEM_TIMER\n#define IRQ_STACK_BASE (\d+)u', f.read()).group(1))


def device_facts(image, label):
    """(address, size, line) of a device with a driver: the generated C header has them, not devicetree_facts.h."""
    with open(os.path.join(os.path.dirname(image.path), 'gen', 'devicetree_generated.h'), encoding='utf-8') as f:
        text = f.read()
    return tuple(int(re.search(rf'#define KW_DT_{label}_{n}\s+(0x[0-9a-fA-F]+|\d+)', text).group(1), 0)
                 for n in ('REG_BASE', 'REG_SIZE', 'IRQ'))


def library(folder):
    cc = next((c for c in (os.environ.get('CC'), 'cc', 'gcc', 'clang') if c and shutil.which(c)), None)
    if cc is None:
        return None
    models = [os.path.join(ROOT, 'tests', 'models', f) for f in ('xtimer_model.c', 'clk_reg_model.c', 'kw_regfile.c')]
    out = os.path.join(folder, 'libmodels.so')
    subprocess.run([cc, '-shared', '-fPIC', '-O1', '-std=c11', '-I' + os.path.join(ROOT, 'arch', 'sim'), *models, '-o', out],
                   check=True, timeout=500)     # the machine may be busy
                                                # 머신이 바쁠 수 있다.
    return out


class Stack:
    """The deepest point of the handler stack of any core, looked for at every instruction."""

    def __init__(self, machine):
        self.machine, self.used, self.where = machine, 0, ''
        base, size = machine.fw.symbol('kw_arch_hstack'), machine.image.options['HANDLER_STACK_SIZE']
        self.top = [base + (i + 1) * size for i in range(machine.image.cores)]

    def look(self, index, pc, text):
        core = self.machine.cores[index]
        if core.ipsr and self.top[index] - core.msp > self.used:
            self.used, self.where = self.top[index] - core.msp, self.machine.symbolize(pc)


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('stub')
    p.add_argument('firmware')
    p.add_argument('--schedule', choices=('lockstep', 'cycles'), default='lockstep')
    p.add_argument('--seed', type=int, default=1)
    p.add_argument('--steps', type=int, default=20_000_000)
    p.add_argument('--measure', action='store_true')
    a = p.parse_args()
    image = Image(a.firmware)
    with tempfile.TemporaryDirectory(prefix='kwsystimer-') as folder:
        models = library(folder)
        if models is None:
            print('no C compiler of the host')
            return 77
        m = Board(a.stub, image, schedule=a.schedule, seed=a.seed)
        base, size, line = device_facts(image, 'TIMER0')
        sim = KwSim(m, models, cycles_per_us=image.options['CPU_HZ'] // 1_000_000)
        # The counter wraps in the first milliseconds.
        # 처음 몇 밀리초 안에 카운터가 한 바퀴 돈다.
        sim.attach('xtimer', base, size, irqs=[line], params=[0xFFFFF000, 1_000_000])

        def tick():
            sim.tick()
            m.at(m.steps + GAP, tick)
        m.at(GAP, tick)
        stack = Stack(m)
        m.trace = stack.look
        try:
            why = m.run(a.steps)
        except EmuError as e:
            return verdict(False, f'{image.name}: {str(e)[:1800]}')
    values = ', '.join(f'{name} {m.var(name)}' for name in ('sleeps', 'timeouts', 'timer_runs', 'work_runs', 'early', 'late', 'back'))
    values += f", worst {[m.var('worst', i) for i in range(4)]}"
    need = stack.used + FRAME + PAD + LINE
    marks = f'handler stack: {stack.used} bytes at {stack.where}, {need} with a device line on top'
    text = f'{image.name}: {image.cores} cores, {a.schedule}: {why}, exit code {m.exit_code}, {m.steps} steps; {values}; {marks}'
    problems = [f'the model: {v}' for v in sim.violations[:5]]
    if image.options['TICK_FROM_SYSTIMER'] and any(core.st_csr & 1 for core in m.cores):
        problems.append('SysTick runs, although the tick comes from the device')
    if not a.measure and need + MARGIN > rule():
        problems.append(f'IRQ_STACK_BASE {rule()} of drivers/core/kw_irq.c is less than {need} + {MARGIN}')
    return verdict(why == 'exit' and m.exit_code == 0, text, problems)


if __name__ == '__main__':
    sys.exit(main())

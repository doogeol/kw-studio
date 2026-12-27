#!/usr/bin/env python3
"""How much of its handler stack a core needs, measured on tests/target/kernel/hstack.c.

  run_stack.py STUB FIRMWARE [--seeds N] [--limit EXCEPTION=BYTES]... [--json FILE]

Follows the stack pointer of core 0, which takes the device lines, from instruction to instruction, while the lines are
pended at random. For each exception: the most bytes between its first instruction and its deepest point, without what
nests on it. An exception of a more urgent priority may come at that very point, so the most that the handlers can need
together is the sum over the priorities of the deepest handler of each, plus a frame of the CPU with a pad word for every
one that interrupts another. That is a bound for these handlers, not only what a run happened to meet.

  --seeds    runs with other times of the lines, default 3
  --limit    fails if this goes deeper: an exception, "line" for the deepest device line, "one-level" for the handlers of the
             kernel with one priority of device lines, "all" for the sum
Exit status 0: the firmware came to its end, nothing went deeper than its bound or limit, and the sum fits the stack."""
import argparse
import json
import random
import sys

from kwrun import EmuError, Board, Image, verdict

FRAME, PAD = 32, 4
ENTRIES = ('kw_sched_swap', 'kw_irq_dispatch', 'kw_tick_isr', 'kw_arm_ipi_isr')
NAMES = {2: 'NMI', 3: 'HardFault', 11: 'SVCall', 14: 'PendSV', 15: 'SysTick'}


class Follower:
    """Trace hook: the exceptions that are active on core 0 and the deepest point of each. Also, on every core: the stack
    pointer is a multiple of 8 where C code is entered from the exception entries (AAPCS).

    An exception can end and come again without an instruction of another one between: it is pended once more while a less
    urgent one, PendSV, is being entered behind it, and preempts that one before its first instruction. The number is the
    same, the stack pointer is lower by the frame of the other. Its first instruction tells that it is a new activation; without
    that the frame would count as stack of the handler. `lowest`, the depth of all together, has it in any case."""

    def __init__(self, machine, top):
        self.cores, self.entered, self.odd = machine.cores, set(), set()
        self.entries = {machine.fw.symbol(name) & ~1: name for name in ENTRIES if machine.fw.symbol(name)}
        self.core, self.active, self.deepest, self.lowest, self.top = machine.cores[0], [], {}, top, top
        machine.trace = self.step

    def step(self, index, pc, text):
        if pc in self.entries:
            (self.odd if self.cores[index].msp & 7 else self.entered).add(self.entries[pc])
        if index:
            return
        number, sp, active = self.core.ipsr, self.core.msp, self.active
        if not number:
            active.clear()
            return
        while active and active[-1][0] != number and sp >= active[-1][1]:       # that one has ended
            # 해당 실행은 끝났다.
            active.pop()
        if not active or active[-1][0] != number:
            active.append((number, sp, pc))
        elif pc == active[-1][2] and sp < active[-1][1]:                        # entered again, over the frame of another one
            # 다른 프레임 위에 다시 진입했다.
            active[-1] = (number, sp, pc)
        used = active[-1][1] - sp
        if used > self.deepest.get(number, -1):
            self.deepest[number] = used
        self.lowest = min(self.lowest, sp)


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('stub')
    p.add_argument('firmware')
    p.add_argument('--seeds', type=int, default=3)
    p.add_argument('--limit', action='append', default=[])
    p.add_argument('--json')
    a = p.parse_args()
    image = Image(a.firmware)
    f = image.facts
    names = {**NAMES, 16 + f['KW_DT_IPI_IRQ']: 'IPI'} if image.cores > 1 else dict(NAMES)
    lines = {16 + f[f'KW_DT_LINE{n}_IRQ']: f[f'KW_DT_LINE{n}_IRQ_PRIO'] for n in range(3)}
    levels = f['KW_DT_IRQ_PRIO_LEVELS']
    priority = {14: levels - 1, 15: levels - 1, 16 + f['KW_DT_IPI_IRQ']: f['KW_DT_IPI_IRQ_PRIO'], **lines}
    deepest, lowest = {}, 0
    for seed in range(1, a.seeds + 1):
        m = Board(a.stub, image, schedule='cycles', seed=seed)
        rnd, top = random.Random(seed), m.fw.symbol('kw_arch_hstack') + image.options['HANDLER_STACK_SIZE']

        def pend(m=m, rnd=rnd):                         # all lines, close enough together to nest, then time for the threads
                                                        # 중첩되도록 모든 라인을 짧은 간격으로 발생시킨 뒤 스레드가 실행될 시간을
                                                        # 준다.
            for number in lines:
                m.at(m.steps + rnd.randrange(1, 400), lambda number=number: m.cores[0].set_pending(number - 16))
            m.at(m.steps + rnd.randrange(16000, 32000), pend)
        m.run(1_000_000, until=m.fw.symbol('main'))
        follower = Follower(m, top)
        pend()
        try:
            why = m.run(20_000_000)
        except EmuError as e:
            return verdict(False, f'{image.name}: seed {seed}: {str(e)[:1500]}')
        if why != 'exit' or m.exit_code != 0 or not all(m.var('handled', n) for n in range(3)):
            return verdict(False, f'{image.name}: seed {seed}: {why}, exit code {m.exit_code}, lines '
                                  f'{[m.var("handled", n) for n in range(3)]}')
        missing = {'kw_sched_swap', 'kw_irq_dispatch'} - follower.entered
        if follower.odd or missing:
            return verdict(False, f'{image.name}: seed {seed}: entered with a stack pointer that is no multiple of 8: '
                                  f'{sorted(follower.odd)}; never entered: {sorted(missing)}')
        for number, used in follower.deepest.items():
            deepest[number] = max(used, deepest.get(number, 0))
        lowest = max(lowest, top - follower.lowest)
    unknown = [n for n in deepest if n not in priority]
    if unknown:
        return verdict(False, f'{image.name}: exceptions {unknown} have occurred')
    by_level = {}
    for number, used in deepest.items():
        by_level[priority[number]] = max(used, by_level.get(priority[number], 0))
    whole = sum(by_level.values()) + (len(by_level) - 1) * (FRAME + PAD)
    # The rule of drivers/core/kw_irq.c counts one level of device lines with the kernel, and more of them one by one.
    # drivers/core/kw_irq.c의 규칙은 장치 라인 한 단계를 커널과 함께 세고 추가 단계는 하나씩 따로 센다.
    line = max(deepest[n] for n in lines)
    kernel = whole - (len(lines) - 1) * (FRAME + PAD) - sum(deepest[n] for n in lines) + line
    result = {names[n]: used for n, used in deepest.items() if n not in lines}
    result.update({'line': line, 'one-level': kernel, 'all': whole})
    limits = dict(x.split('=') for x in a.limit)
    problems = [f'{n}: {result[n]} bytes, limit {limits[n]}' for n in limits if result[n] > int(limits[n])]
    if lowest > whole:
        problems.append(f'a run went {lowest} bytes deep, more than the bound of {whole}')
    if whole > image.options['HANDLER_STACK_SIZE']:
        problems.append(f'the bound of {whole} bytes is more than the stack')
    if a.json:
        with open(a.json, 'w', encoding='utf-8') as out:
            json.dump({'cores': image.cores, 'seen': lowest, **result}, out)
    return verdict(True, f'{image.name}: {image.cores} cores: bytes of handler stack: ' +
                   ', '.join(f'{n} {used}' for n, used in result.items()) + f'; seen {lowest}', problems)


if __name__ == '__main__':
    sys.exit(main())

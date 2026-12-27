#!/usr/bin/env python3
"""Saturation of the kernel lock (tests/target/kernel/sat.c): every core takes it for ever.

  run_sat.py STUB FIRMWARE [--schedule lockstep|cycles] [--pauses N] [--steps N]

One run for each pause of 0..N-1 loops between two holds. Exit status 0 iff no core got less than 25 % of the mean in any
of them and no count was lost."""
import argparse
import sys

from kwrun import Board, Image, verdict


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('stub')
    p.add_argument('firmware')
    p.add_argument('--schedule', choices=('lockstep', 'cycles'), default='lockstep')
    p.add_argument('--pauses', type=int, default=41)
    p.add_argument('--steps', type=int, default=120_000)
    a = p.parse_args()
    image = Image(a.firmware)
    n, worst, starved, lost, total = image.cores, (1e9, None, None), 0, 0, 0
    for pause in range(a.pauses):
        m = Board(a.stub, image)
        m.run(1_000_000, until=lambda _: all(m.var('ready', i) == 1 for i in range(n)))
        if any(m.var('ready', i) != 1 for i in range(n)):
            return verdict(False, f'{image.name}: not every core has started')
        m.set_var('pause_turns', pause)
        m.set_schedule(a.schedule)
        m.set_var('go', 1)
        m.run(a.steps)
        counts = [m.var('acquired', i) for i in range(n)]
        lost += abs(m.var('shared') - sum(counts)) > 1          # a core may stand between its two counts
                                                                # 코어가 두 번의 카운트 사이에 멈춰 있을 수 있다.
        starved += min(counts) <= 1
        worst = min(worst, (100.0 * min(counts) * n / sum(counts), pause, counts), key=lambda x: x[0])
        total += sum(counts)
    return verdict(worst[0] >= 25 and not lost,
                   f'{image.name}: {n} cores, {a.schedule}, {a.pauses} pauses: starved in {starved}, worst share '
                   f'{worst[0]:.0f} % of the mean (pause {worst[1]}: {worst[2]}), {total} acquisitions, counts lost in {lost}')


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""Lets a frame start between any two instructions of the soft stage behind its first entry, on scripts/kwemu.

  run_torn.py STUB FIRMWARE

Firmware: tests/target/trig/torn.c, on a chip with one core. In round n of the firmware the line of the source is raised before
the n-th instruction that runs outside a critical section after fn_long() has returned. The second entry of the list is late in
every round and must not run. The last rounds find no such instruction any more: then every place has been tried.

Exit status: 0 good, 1 bad."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, 'kernel'))
from kwrun import Board, Image, verdict                                         # noqa: E402

LEAST = 50              # places at least; the firmware itself checks that frames started before and after the second decision
                        # 최소 위치 수다. 두 번째 결정 전후에 프레임이 시작됐는지는 펌웨어 자체가 확인한다.
STEPS = 60_000_000


class Raiser:
    def __init__(self, m, line):
        self.m, self.line, self.cpu = m, line, m.cores[0]
        self.low = m.fw.symbol('fn_long') & ~1
        self.high = self.low + m.fw.sizes['fn_long']
        self.behind = False                     # fn_long() has run in this round
                                                # 이번 차례에 fn_long()이 실행됐다.
        self.passed = 0                         # instructions since then
                                                # 이후의 명령 수
        self.places, self.ran = [], 0

    def hook(self, _core, pc, _text):
        ran = self.m.var('ran')
        if ran != self.ran:
            self.ran = ran
            print(f'round {self.m.var("rounds")}: the second entry ran; the frame started before {self.places[-1]}')
        if not self.m.var('armed'):
            self.behind, self.passed = False, 0
        elif self.low <= pc < self.high:
            self.behind = True
        elif self.behind and self.cpu.xpsr & 0x1FF and not self.cpu.primask and not self.cpu.basepri:
            if self.passed == self.m.var('rounds'):
                self.places.append(f'{self.m.symbolize(pc)} ({pc:#x})')
                self.m.set_var('armed', 0)
                self.cpu.set_pending(self.line)
            self.passed += 1


def main(args):
    if len(args) != 2:
        print(__doc__)
        return 1
    image = Image(args[1])
    m = Board(args[0], image, schedule='cycles')
    raiser = Raiser(m, image.facts['KW_DT_SOURCE_IRQ'])
    while m.var('failed_at') != 0:              # until the image has cleared its .bss: `ran` means nothing before
                                                # 이미지가 .bss를 지울 때까지 기다린다. 그전에는 ran에 의미가 없다.
        m.run(1000)
    m.trace = raiser.hook
    why = m.run(STEPS)
    places, ran, rounds = raiser.places, m.var('ran'), m.var('rounds')
    if places:
        print(f'from {places[0]} to {places[-1]}')
    return verdict(why == 'exit' and m.exit_code == 0 and ran == 0 and LEAST <= len(places) < rounds,
                   f'{image.name}: {why}, exit code {m.exit_code}, line {m.var("failed_at")} of torn.c; {len(places)} places in '
                   f'{rounds} rounds; the second entry ran {ran} times and was dropped {m.var("drops")} times for the next frame, '
                   f'{m.var("deadlines")} times for the deadline')


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

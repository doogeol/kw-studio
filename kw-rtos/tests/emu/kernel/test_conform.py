#!/usr/bin/env python3
"""The compiled software lock against its checked model (../kwlockmc.py).

  test_conform.py STUB FIRMWARE [--steps N]

The firmware is tests/target/kernel/sat.c with the lock words in a region of their own (shared.overlay.dts), which is a
device here: every access of a core to a flag, a wish or the turn word must be the one that the model takes next."""
import argparse
import sys

from kwrun import EmuError, Board, Image, verdict
from kwlockmc import Turn, WordFlags

RUNS = (('lockstep', 1), ('cycles', 1), *(('random', seed) for seed in range(1, 6)))


def expected(state, i, n):
    """Access of the next step of the model for core i: (kind, variable, index, value or None)."""
    pc = state[0]
    fixed = {'R': ('W', 'want', i, 1), 'd1': ('R', 'turn', 0, None), 'C': ('W', 'want', i, 0), 'x1': ('R', 'turn', 0, None),
             'x4': ('W', 'flag', i, 0)}
    if pc in fixed:
        return fixed[pc]
    if pc in ('d2', 'x2'):
        return 'R', 'want', state[1], None
    if pc == 'x3':
        return 'W', 'turn', 0, (state[1] + 1) % n
    what = state[1]
    if what[0] in ('raise', 'drop'):
        return 'W', 'flag', i, 1 if what[0] == 'raise' else 0
    return 'R', 'flag', what[1], None                   # looks at the others, waits for one
                                                        # 다른 것들은 살펴보고 하나를 기다린다.


class Watched(Board):
    """The shared region as a device that follows the model."""

    def map_more(self, facts):
        n = self.image.cores
        self.memory, self.names, self.count, self.on = {}, {}, 0, False
        self.model = Turn(WordFlags(n))
        self.words, self.states = self.model.init, [('R',)] * n
        self.map_mmio(facts['KW_DT_SHARED_RAM_BASE'], facts['KW_DT_SHARED_RAM_SIZE'], self.load, self.store)

    def watch(self):
        n = self.image.cores
        for symbol, name, words in (('swl_flag', 'flag', n), ('swl_want', 'want', n), ('swl_turn', 'turn', 1)):
            for k in range(words):
                self.names[self.fw.symbol(symbol) + 4 * k] = (name, k)
        self.on = True

    def check(self, core, kind, addr, value):
        if not self.on or addr not in self.names:
            return
        n = self.image.cores
        name, k = self.names[addr]
        want, have = expected(self.states[core], core, n), (kind, name, k, value if kind == 'W' else None)
        if have != want:
            raise EmuError(f'access {self.count}: core {core} did {have}, the model takes {want}')
        at = {'flag': k, 'want': n + k, 'turn': 2 * n}[name]
        if kind == 'R' and self.words[at] != value:
            raise EmuError(f'access {self.count}: {name}[{k}] is {value}, {self.words[at]} in the model')
        self.states[core], self.words = self.model.step(core, self.states[core], self.words)
        self.count += 1

    def load(self, addr, size, core):
        value = self.memory.get(addr, 0xA5A5A5A5)
        self.check(core, 'R', addr, value)
        return value

    def store(self, addr, size, value, core):
        self.memory[addr] = value
        self.check(core, 'W', addr, value)


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('stub')
    p.add_argument('firmware')
    p.add_argument('--steps', type=int, default=150_000)
    a = p.parse_args()
    image, total = Image(a.firmware), 0
    for schedule, seed in RUNS:
        m = Watched(a.stub, image, schedule=schedule, seed=seed)
        text = f'{image.name}: {image.cores} cores, {schedule}, seed {seed}'
        if m.run(3_000_000, until=m.fw.symbol('main')) != 'until':              # the start code has cleared the words
            # 시작 코드가 워드를 지웠다.
            return verdict(False, f'{text}: main() was not reached')
        m.watch()
        m.set_var('go', 1)
        try:
            why = m.run(a.steps)
        except EmuError as e:
            return verdict(False, f'{text}: {str(e)[:400]}')
        if why != 'max_steps' or not all(m.var('acquired', i) > 1 for i in range(image.cores)):
            return verdict(False, f'{text}: {why}, not every core took the lock')
        total += m.count
    return verdict(total > 0, f'{image.name}: {image.cores} cores: {total} accesses equal to the model')


if __name__ == '__main__':
    sys.exit(main())

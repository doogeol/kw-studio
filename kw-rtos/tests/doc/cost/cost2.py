#!/usr/bin/env python3
"""Measures the paths of cost2.c on scripts/kwemu and prints one line per path: <key><TAB><cycles>.

  cost2.py STUB FIRMWARE.elf PREFIX

Cortex-M0, documented cycle counts, zero wait states, nobody else active; the shortest of the calls."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'emu', 'kernel'))
from kwrun import Board, Image                                                  # noqa: E402

PATHS = {1: 'poll_1', 2: 'poll_2', 3: 'poll_4', 4: 'poll_8', 5: 'signal_raise', 6: 'signal_reset', 10: 'pipe_write_16',
         11: 'pipe_read_16', 12: 'ring_put_16', 13: 'ring_get_16', 20: 'work_submit_cancel', 21: 'work_submit_again',
         22: 'dwork_schedule_cancel', 23: 'workq_flush'}
END = 0x80


class Marks(Board):
    def map_more(self, facts):
        self.began, self.best = {}, {}
        self.map_mmio(0x40003000, 4, None, self.mark)

    def mark(self, addr, size, value, core):
        if not value & END:
            self.began[value] = self.steps
        else:
            path = value & ~END
            took = self.steps - self.began.pop(path)
            self.best[path] = min(took, self.best.get(path, took))


def main(stub, firmware, prefix):
    m = Marks(stub, Image(firmware), schedule='cycles')
    why = m.run(20_000_000)
    if why != 'exit' or m.exit_code != 0:
        print(f'{why}, exit code {m.exit_code}', file=sys.stderr)
        return 1
    for path, name in PATHS.items():
        if path in m.best:
            print(f'{prefix}.{name}\t{m.best[path] - m.best[0]}')
    return 0


if __name__ == '__main__':
    sys.exit(main(*sys.argv[1:]))

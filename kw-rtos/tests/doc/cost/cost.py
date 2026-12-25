#!/usr/bin/env python3
"""Measures the paths of cost.c on scripts/kwemu and prints one line per path: <key><TAB><cycles>.

  cost.py STUB FIRMWARE.elf PREFIX

Cortex-M0, documented cycle counts, zero wait states, nobody else active; the shortest of the calls."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'emu', 'kernel'))
from kwrun import Board, Image                                                  # noqa: E402

PATHS = {1: 'tick_get', 2: 'thread_self', 3: 'irq_lock_unlock', 4: 'spin_lock_unlock', 5: 'atomic_inc', 6: 'sem_give', 7: 'sem_take',
         8: 'mutex_lock_unlock', 9: 'evt_set', 10: 'msgq_send', 11: 'msgq_recv', 12: 'queue_append', 13: 'queue_get',
         14: 'pool_alloc_free', 15: 'heap_alloc_free', 16: 'stack_push_pop', 17: 'timer_start_stop', 18: 'thread_notify',
         20: 'drv_direct', 21: 'drv_thin', 30: 'wake_same_core', 31: 'wake_other_core'}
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

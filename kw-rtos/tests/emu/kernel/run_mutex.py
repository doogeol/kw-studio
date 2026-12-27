#!/usr/bin/env python3
"""The mutex of the kernel as machine code against the properties that kwmutexmc.py checks in its model.

  run_mutex.py STUB FIRMWARE [--schedule lockstep|cycles|random] [--seed N]

The firmware is tests/target/kernel/mutex.c. Whenever no core has interrupts masked, nobody holds the kernel lock or the lock
of the mutex, and then:
  - with somebody in the queue the mutex has an owner, which is alive, linked and not in the queue itself;
  - the number of mutexes of each thread is right;
  - the owner has the priority of the first in the queue or its own, whichever is more urgent, and all others have their
    own: a waiter that gives up takes its boost along at once; and the mutex is linked only while somebody waits;
  - the count of waiters is not below the length of the queue.
Exit status 0 iff all of that held, and the firmware has seen every way out of a call and has ended well."""
import argparse
import sys

from kwrun import Board, EmuError, Image, verdict

DEAD = 5                                                        # enum kw_thread_state in kw/kw.h
                                                                # kw/kw.h의 enum kw_thread_state
WAYS = ('taken', 'refused', 'timed_out', 'masked_out')


class Watched(Board):
    checks, last = 0, None

    def look(self, _):
        """Called after every step. Returns the end of the run."""
        for core in self.cores[:self.image.cores]:              # the others stay in the stub
                                                                # 나머지는 스텁에 머문다.
            if core.primask:
                return False
        t = self.table
        now = (self.read32(t[0]), self.read32(t[1]), self.read32(t[2]), self.read8(t[3]))
        if now == self.last:                                    # nothing has changed since
                                                                # 이후로 달라진 것이 없다.
            return False
        self.last = now
        self.checks += 1
        _, node, prio, base, mutexes, state = t[3:9]
        queue, at = [], now[0]
        while at != t[0]:
            queue.append(at - node)
            at = self.read32(at)
        _, owner, waiting, linked = now
        wrong = []
        if queue and (not owner or owner in queue or not linked or self.read8(owner + state) == DEAD):
            wrong.append('the queue has no good owner')
        if linked and not queue:
            wrong.append('the mutex is linked and nobody waits')
        if waiting < len(queue):
            wrong.append('too few waiters are counted')
        for thread in t[9:]:
            own, have = self.read8(thread + base), self.read8(thread + prio)
            if self.read16(thread + mutexes) != (thread == owner) + (thread == self.other_owner()):
                wrong.append(f'thread {thread:#x} counts {self.read16(thread + mutexes)} mutexes')
            if thread == owner and linked:
                want = min([own] + [self.read8(w + prio) for w in queue])
                if have > want:
                    wrong.append('the owner is less urgent than a waiter')
                elif have < want:
                    wrong.append('the owner keeps the priority of a waiter that has gone')
            elif have != own:
                wrong.append(f'thread {thread:#x} has priority {have}, its own is {own}')
        if wrong:
            raise EmuError(f'step {self.steps}: owner {owner:#x}, queue {[hex(q) for q in queue]}, linked {linked}, '
                           f'counted {waiting}: ' + '; '.join(wrong))
        return False

    def other_owner(self):
        return self.read32(self.done)


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('stub')
    p.add_argument('firmware')
    p.add_argument('--schedule', default='lockstep')
    p.add_argument('--seed', type=int, default=1)
    a = p.parse_args()
    image = Image(a.firmware)
    m = Watched(a.stub, image, schedule=a.schedule, seed=a.seed)
    problems = []
    try:
        if m.run(20_000_000, until=m.fw.symbol('kw_kernel_start')) != 'until':
            raise EmuError(f'the firmware has not started the kernel, exit code {m.exit_code}')
        at = m.var('places')
        m.table = [m.read32(at + 4 * i) for i in range(12)]
        m.done = m.fw.symbol('done_lock') + m.table[1] - m.table[0]
        m.run(30_000_000, until=m.look)
    except EmuError as e:
        problems.append(str(e).split('\n')[0])
    seen = {n: m.var(n) for n in WAYS}
    if m.exit_code != 0 and not problems:
        problems.append(f'exit code {m.exit_code}, bad = {m.var("bad")}')
    if not all(seen.values()) or m.checks < 500:
        problems.append(f'not every way out of a call was seen: {seen}, {m.checks} states looked at')
    return verdict(not problems, f'{image.name} {a.schedule} {a.seed}: {m.checks} states, ' +
                   ', '.join(f'{n} {v}' for n, v in seen.items()), problems)


if __name__ == '__main__':
    sys.exit(main())

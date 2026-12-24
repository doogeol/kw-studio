#!/usr/bin/env python3
"""Explicit-state check of the mutex (kernel/kw_sync.c), every order of its steps.

  kwmutexmc.py [ALGORITHM...] [--threads N] [--cores N] [--write]

Threads lock and unlock one mutex in every way that the interface offers: without limit, with a time limit, as an attempt,
again while they own it, with interrupts masked (KW_EISR), and unlock without owning it (KW_EPERM). At any time a limit may
run out and a thread may be ended (kw_thread_scan_range(): as soon as it owns no mutex). A call from an interrupt handler
changes nothing: it is not part of the model. One access that another core could see is one step; what only the holder of
a lock sees goes along with the step before. Spinlocks are words that one thread takes at a time: kwlockmc.py checks how
they are made. A thread that has masked interrupts keeps its core, so at most `cores` of them are masked at once, and with
one core nobody else moves meanwhile.

Checked in every state:
  owner     with somebody in the queue the mutex has an owner, which is alive and not in the queue itself
  exclusive nobody but the owner is between a successful lock and its unlock
  urgent    with the kernel lock free the owner has the priority of the first in the queue or its own, whichever is more
            urgent, and everybody else has its own. So a waiter that gives up takes its boost along at once, whenever it runs
  linked    with the kernel lock free the mutex is linked to its owner exactly while somebody is in the queue
  count     the number of mutexes a thread owns is right whenever its core could switch: a thread is ended by that number
  rest      with no call under way: nobody counted as a waiter, no boost, nothing linked
  ends      from every state there is a way to a state with all threads outside and the mutex free
KW_EAGAIN and KW_EISR need no check: they are given under the object lock, after the look at the owner.

Algorithms: "short", which the kernel has: lock takes a mutex without an owner, unlock looks whether it is linked to the boosts
of its owner, which it is from the first waiter to the hand-over; "present", which looks at the number of waiters as well;
"word", for several cores: compare-and-swap of the owner word, which has a bit for "somebody waits", and no object lock. The
others have a defect each and must be found. Expected results: kwmutexmc.expect. Three threads never have more than three cores
masked at once, so "cores 3" stands for more. "short --threads 4 --cores 4" has millions of states and needs more than 1 GB: by
hand only."""
import argparse
import os
import sys
from collections import namedtuple

S = namedtuple('S', 'owner nest nwait linked queue klock mlock prio count threads bit')
# owner, klock, mlock: thread + 1, 0 = none. queue: mask of threads; a lower number is more urgent. threads: (pc, operation,
# depth) each. bit: "somebody waits" of the algorithm "word".
FOREVER, TIMED, TRY, MASKED = 'forever', 'timed', 'try', 'masked'
OUT, DEAD, BLOCKED = 'out', 'dead', 'blocked'


class Wrong(Exception):
    pass


def first(queue):
    return (queue & -queue).bit_length() - 1


def put(t, i, v):
    return t[:i] + (v,) + t[i + 1:]


class Mutex:
    """The mutex of the kernel. A step function returns the list of (state, new thread state)."""
    looks = False               # both calls look at the number of waiters, too: see "present"
    count_late = False          # defect: the number of owned mutexes changes behind the unmask
    no_boost = False            # defect: a waiter does not lend its priority
    keeps_boost = False         # defect: a waiter that gives up leaves the boost, until it runs or for ever
    dead_boost = False          # defect: a waiter that is ended leaves the boost
    keeps_link = False          # defect: the mutex stays linked when the last waiter gives up
    forgets_link = False        # defect: unlock does not see that somebody waits
    leaves_open = False         # defect: the mutex is free between the owner and the waiter it wakes

    def __init__(self, threads):
        self.n = threads

    # ---- parts of the kernel ------------------------------------------------------------------------------------------
    def update(self, s, t):
        """kw_prio_update()"""
        p = t
        if s.owner == t + 1 and s.linked and s.queue:
            p = min(p, first(s.queue))
        return s._replace(prio=put(s.prio, t, p))

    def own(self, s, t):
        """mutex_own()"""
        s = s._replace(owner=t + 1, nest=1)
        return s if self.count_late else s._replace(count=put(s.count, t, s.count[t] + 1))

    def release(self, s, t):
        """kw_mutex_release_locked()"""
        s = s._replace(linked=0, count=put(s.count, t, s.count[t] - 1))
        if s.queue and self.leaves_open:
            w = first(s.queue)
            s = s._replace(owner=0, nest=0, queue=s.queue & ~(1 << w), linked=int(bool(s.queue & ~(1 << w))),
                           threads=put(s.threads, w, ('s0', s.threads[w][1], 0)), nwait=s.nwait - 1)
        elif s.queue:
            w = first(s.queue)
            s = self.own(s._replace(queue=s.queue & ~(1 << w), threads=put(s.threads, w, ('w0', 'ok', 0))), w)
            s = self.update(s._replace(linked=int(bool(s.queue))), w)
        else:
            s = s._replace(owner=0, nest=0)
        return self.update(s, t)

    # ---- the steps of a thread ----------------------------------------------------------------------------------------
    def masked(self, thread):
        pc, op, _ = thread
        return pc not in (OUT, DEAD, BLOCKED, 'own', 's0', 'v0', 'w0', 'late') or op == MASKED

    def begin(self, s, i, thread):
        pc, op, depth = thread
        if pc == OUT:
            return [(s, ('f0', kind, 0)) for kind in (FOREVER, TIMED, TRY, MASKED)] + [(s, ('u0', '', 0))]
        out = [(s, ('u0', '', depth))]                          # own
        return out + [(s, ('f0', FOREVER, depth))] if depth < 2 else out

    def lock(self, s, i, thread):
        """kw_mutex_lock(), the part under the object lock"""
        pc, op, depth = thread
        me = i + 1
        if pc == 'f0':
            return [] if s.mlock else [(s._replace(mlock=me), ('f1', op, depth))]
        if pc == 'f1':
            if s.owner == me:
                return [(s._replace(nest=s.nest + 1), ('fr', 'own', depth + 1))]
            if self.looks and s.nwait:
                return [(s, ('fr', op, 0))]
            return [(s, ('f2', op, depth))]
        if s.owner == 0:                                        # f2
            return [(self.own(s, i), ('fr', 'own', 1))]
        if op == TRY:
            return [(s, ('fr', OUT, 0))]
        return [(s, ('fr', op, 0))]

    def leave(self, s, i, thread):
        """Release of the object lock, and where the thread goes on."""
        _, then, depth = thread
        s = s._replace(mlock=0)
        if then == 'own':
            return [(s, ('late' if self.count_late and depth == 1 else 'own', '', depth))]
        if then == OUT:
            return [(s, (OUT, '', 0))]
        return [(s, ('v0', '', depth) if then == 'unlock' else ('s0', then, 0))]

    def wait(self, s, i, thread):
        """mutex_lock_slow()"""
        pc, op, depth = thread
        me = i + 1
        if pc == 's0':
            return [] if s.klock else [(s._replace(klock=me), ('s1', op, 0))]
        if pc == 's1':
            return [(s._replace(nwait=s.nwait + 1), ('s2', op, 0))]
        if pc == 's2':
            return [] if s.mlock else [(s._replace(mlock=me), ('s3', op, 0))]
        if pc == 's3':
            if s.owner == 0:
                return [(self.own(s, i), ('x0', 'own', 1))]
            if op in (TRY, MASKED):                             # KW_EAGAIN, KW_EISR
                return [(s, ('x0', OUT, 0))]
            s = s._replace(queue=s.queue | 1 << i, linked=1)
            return [(s if self.no_boost else self.update(s, s.owner - 1), ('s4', op, 0))]
        if pc == 's4':
            return [(s._replace(mlock=0), ('s5', op, 0))]
        return [(s._replace(klock=0), (BLOCKED, op, 0))]        # s5

    def wake(self, s, i, thread):
        """The end of kw_wait_finish(), behind kw_wait_commit()"""
        pc, result, _ = thread
        if pc == 'w0':
            return [] if s.klock else [(s._replace(klock=i + 1), ('w1', result, 0))]
        return [(s._replace(nwait=s.nwait - 1), ('kr', 'own', 1) if result == 'ok' else ('kr', OUT, 0))]     # w1

    def unlock(self, s, i, thread):
        """kw_mutex_unlock() and mutex_unlock_slow()"""
        pc, op, depth = thread
        me = i + 1
        if pc == 'u0':
            return [] if s.mlock else [(s._replace(mlock=me), ('u1', op, depth))]
        if pc == 'u1':
            if s.owner != me:
                if depth:
                    raise Wrong('exclusive')
                return [(s, ('fr', OUT, 0))]
            if s.nest > 1:
                return [(s._replace(nest=s.nest - 1), ('fr', 'own', depth - 1))]
            slow = (s.nwait and self.looks) or (s.linked and not self.forgets_link)
            return [(s, ('fr', 'unlock', depth) if slow else ('u2', op, depth))]
        if pc == 'u2':
            return [(s._replace(owner=0, nest=0, count=put(s.count, i, s.count[i] - 1)), ('fr', OUT, 0))]
        if pc == 'v0':
            return [] if s.klock else [(s._replace(klock=me), ('v1', op, depth))]
        if pc == 'v1':
            return [(s._replace(nwait=s.nwait + 1), ('v2', op, depth))]
        if pc == 'v2':
            return [] if s.mlock else [(s._replace(mlock=me), ('v3', op, depth))]
        return [(self.release(s, i), ('x0', OUT, 0))]           # v3

    def end(self, s, i, thread):
        """kw_slow_leave(), kw_unlock()"""
        pc, then, depth = thread
        if pc == 'x0':
            return [(s._replace(nwait=s.nwait - 1), ('x1', then, depth))]
        if pc == 'x1':
            return [(s._replace(mlock=0), ('kr', then, depth))]
        return [(s._replace(klock=0), ('late' if self.count_late and then == 'own' and depth == 1 else then, '', depth))]

    def late(self, s, i, thread):
        return [(s._replace(count=put(s.count, i, s.count[i] + 1)), ('own', '', thread[2]))]

    STEPS = {OUT: 'begin', 'own': 'begin', 'fr': 'leave', 'kr': 'end', 'late': 'late'}
    STEPS.update({k: 'lock' for k in ('f0', 'f1', 'f2')}, **{k: 'wait' for k in ('s0', 's1', 's2', 's3', 's4', 's5')},
                 **{k: 'wake' for k in ('w0', 'w1')}, **{k: 'end' for k in ('x0', 'x1')},
                 **{k: 'unlock' for k in ('u0', 'u1', 'u2', 'v0', 'v1', 'v2', 'v3')})

    # ---- everything that may happen next ------------------------------------------------------------------------------
    def successors(self, s, cores):
        masked = [self.masked(t) for t in s.threads]
        for i, thread in enumerate(s.threads):
            if thread[0] in (DEAD, BLOCKED) or sum(masked) - masked[i] >= cores:
                continue
            for after, own in getattr(self, self.STEPS[thread[0]])(s, i, thread):
                yield after._replace(threads=put(after.threads, i, own))
        if s.klock or sum(masked) >= cores:                     # the tick and kw_thread_scan_range() need a core and the lock
            return
        for i, (pc, op, _) in enumerate(s.threads):
            if pc == BLOCKED and s.mlock:                       # both need the object lock, too
                continue
            if pc == BLOCKED and op == TIMED:
                yield self.left(s, i, not self.keeps_boost)._replace(threads=put(s.threads, i, ('w0', TIMED, 0)))
            if pc != DEAD and not masked[i] and s.count[i] == 0:
                yield self.ended(s, i, pc)

    def left(self, s, i, drop):
        """leave_queue() without the mutex, kw_mutex_waiter_left()"""
        s = s._replace(queue=s.queue & ~(1 << i))
        if not s.queue and not self.keeps_link:
            s = s._replace(linked=0)
        return self.update(s, s.owner - 1) if s.owner and drop else s

    def ended(self, s, i, pc):
        """abort_locked() and thread_reap()"""
        if pc == BLOCKED:
            s = self.left(s, i, not self.dead_boost)
        if pc in (BLOCKED, 'w0'):
            s = s._replace(nwait=s.nwait - 1)
        return s._replace(threads=put(s.threads, i, (DEAD, '', 0)))

    # ---- the properties -----------------------------------------------------------------------------------------------
    def check(self, s):
        if s.queue and not s.mlock and (not s.owner or s.threads[s.owner - 1][0] == DEAD or s.queue >> (s.owner - 1) & 1):
            raise Wrong('owner')
        if s.owner and s.threads[s.owner - 1][0] == DEAD:
            raise Wrong('owner')
        for i, thread in enumerate(s.threads):
            if (thread[0] == 'own' or thread[:2] == ('fr', 'own')) and s.owner != i + 1:
                raise Wrong('exclusive')
            if thread[0] != DEAD and not self.masked(thread) and s.count[i] != (s.owner == i + 1):
                raise Wrong('count')
        if not s.klock:
            for i, thread in enumerate(s.threads):
                want = min(i, first(s.queue)) if s.owner == i + 1 and s.queue else i
                if thread[0] != DEAD and s.prio[i] != want:
                    raise Wrong('urgent')
            if s.linked != bool(s.queue):
                raise Wrong('linked')
        if self.quiet(s) and (s.nwait or s.queue or s.linked or s.klock or s.mlock or s.bit or
                              any(p != i for i, p in enumerate(s.prio) if s.threads[i][0] != DEAD)):
            raise Wrong('rest')

    def quiet(self, s):
        return not s.owner and all(t[0] in (OUT, DEAD) for t in s.threads)


class Present(Mutex):
    looks = True


class Word(Mutex):
    """lock: compare-and-swap 0 -> owner; unlock: owner -> 0, which fails when the bit is set. Whoever waits sets the bit
    under the kernel lock; from then on only its holder changes the word."""
    no_bit = False              # defect: whoever waits does not set the bit

    def lock(self, s, i, thread):
        pc, op, depth = thread
        if pc == 'f0':
            return [(s, ('f1', op, depth))]
        if s.owner == i + 1:                                    # f1: only the owner itself can have put this value there
            return [(s._replace(nest=s.nest + 1), ('own', '', depth + 1))]
        if s.owner == 0:                                        # the compare-and-swap succeeds
            return [(self.own(s, i), ('own', '', 1))]
        return [(s, (OUT, '', 0) if op == TRY else ('s0', op, 0))]

    def wait(self, s, i, thread):
        pc, op, _ = thread
        if pc == 's0':
            return [] if s.klock else [(s._replace(klock=i + 1), ('s1', op, 0))]
        if pc == 's1':                                          # one compare-and-swap: take it, or set the bit
            if s.owner == 0:
                return [(self.own(s, i), ('kr', 'own', 1))]
            if op == MASKED:
                return [(s, ('kr', OUT, 0))]
            return [(s if self.no_bit else s._replace(bit=1), ('s3', op, 0))]
        if pc == 's3':
            if s.owner == 0:
                raise Wrong('owner')
            s = s._replace(queue=s.queue | 1 << i, linked=1)
            return [(self.update(s, s.owner - 1), ('s5', op, 0))]
        return super().wait(s, i, thread)

    def wake(self, s, i, thread):
        pc, result, _ = thread
        if pc == 'w0':
            return [] if s.klock else [(s._replace(klock=i + 1), ('w1', result, 0))]
        return [(s, ('kr', 'own', 1) if result == 'ok' else ('kr', OUT, 0))]

    def unlock(self, s, i, thread):
        pc, op, depth = thread
        if pc == 'u0':
            if s.owner != i + 1:
                if depth:
                    raise Wrong('exclusive')
                return [(s, (OUT, '', 0))]
            if s.nest > 1:
                return [(s._replace(nest=s.nest - 1), ('own', '', depth - 1))]
            return [(s, ('u1', op, depth))]
        if pc == 'u1':
            if s.bit:
                return [(s, ('v0', '', depth))]
            return [(s._replace(owner=0, nest=0, count=put(s.count, i, s.count[i] - 1)), (OUT, '', 0))]
        if pc == 'v0':
            return [] if s.klock else [(s._replace(klock=i + 1), ('v3', op, depth))]
        s = self.release(s, i)
        return [(s._replace(bit=int(bool(s.queue))), ('kr', OUT, 0))]

    def ended(self, s, i, pc):
        return super().ended(s, i, pc)._replace(nwait=0)


def variant(base, **changes):
    return type('Defect', (base,), changes)


ALGORITHMS = {
    'present': Present, 'short': Mutex, 'word': Word,
    # what must be found, on the way that the kernel goes
    'late-count': variant(Mutex, count_late=True), 'no-boost': variant(Mutex, no_boost=True),
    'keeps-boost': variant(Mutex, keeps_boost=True), 'dead-boost': variant(Mutex, dead_boost=True),
    'keeps-link': variant(Mutex, keeps_link=True),
    'forgets-link': variant(Mutex, forgets_link=True), 'left-open': variant(Mutex, leaves_open=True),
    'word-no-bit': variant(Word, no_bit=True),
}


def explore(algorithm, threads, cores, most=3_000_000, show=False):
    """(number of states, 'ok' or the property that does not hold). show: print a shortest way to the violation."""
    m = ALGORITHMS[algorithm](threads)
    start = S(0, 0, 0, 0, 0, 0, 0, tuple(range(threads)), (0,) * threads, ((OUT, '', 0),) * threads, 0)
    number, states, before = {start: 0}, [start], [[]]
    at = 0
    while at < len(states):
        s = states[at]
        try:
            m.check(s)
            for after in m.successors(s, cores):
                k = number.get(after)
                if k is None:
                    k = number[after] = len(states)
                    states.append(after)
                    before.append([])
                before[k].append(at)
        except Wrong as why:
            way = [at]
            while show and way[-1]:
                way.append(before[way[-1]][0])
            for k in way[::-1] if show else ():
                print(' ', *(f'{n}={v}' for n, v in zip(S._fields, states[k]) if n != 'threads'),
                      ' '.join(':'.join(map(str, t)) for t in states[k].threads))
            return at + 1, str(why)
        if len(states) > most:
            return len(states), 'too many states'
        at += 1
    good = [k for k, s in enumerate(states) if m.quiet(s)]      # backwards from every state at rest
    seen = set(good)
    while good:
        for k in before[good.pop()]:
            if k not in seen:
                seen.add(k)
                good.append(k)
    return len(states), 'ok' if len(seen) == len(states) else 'ends'


RUNS = [(a, 3, c) for a in ('present', 'short', 'word') for c in ((2, 3) if a == 'word' else (1, 2, 3))] + \
       [('short', 4, 1)] + [(a, 3, 2) for a in ALGORITHMS if a not in ('present', 'short', 'word')]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('algorithm', nargs='*')
    p.add_argument('--threads', type=int, default=3)
    p.add_argument('--cores', type=int)
    p.add_argument('--write', action='store_true')
    p.add_argument('--show', action='store_true', help='the way to a violation, one state a line')
    a = p.parse_args()
    if a.algorithm:
        for name in a.algorithm:
            for cores in (a.cores,) if a.cores else (1, 2, 3):
                states, result = explore(name, a.threads, cores, show=a.show)
                print(f'algo={name} threads={a.threads} cores={cores} states={states} {result}')
        return 0
    file = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'kwmutexmc.expect')
    lines = []
    for name, threads, cores in RUNS:
        states, result = explore(name, threads, cores)
        lines.append(f'algo={name} threads={threads} cores={cores} states={states} {result}')
    text = '\n'.join(lines) + '\n'
    if a.write:
        with open(file, 'w', encoding='utf-8') as f:
            f.write(text)
        print(text, end='')
        return 0
    with open(file, encoding='utf-8') as f:
        want = f.read()
    print(text, end='')
    if text != want:
        print(f'differs from {file}:\n{want}', end='')
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())

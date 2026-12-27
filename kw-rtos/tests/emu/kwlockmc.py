#!/usr/bin/env python3
"""Explicit-state check of the software lock (arch/common/kw_swlock.c).

One access to a shared word per step, sequentially consistent (the barriers of the C code give that). A core is a
tuple (pc, aux...): "R" outside, "C" inside. The step functions are also what test_conform.py compares the compiled
code with."""
import argparse
import itertools
import os
import sys


def put(t, k, v):
    return t[:k] + (v,) + t[k + 1:]


class WordFlags:
    """One flag word per core: flags_lock() with KW_CFG_SWLOCK_WORD_FLAGS=1."""
    wait = True                 # wait for the lower flag to go down before trying again
                                # 번호가 더 낮은 플래그가 내려갈 때까지 기다린 뒤 다시 시도한다.

    def __init__(self, n):
        self.n, self.init = n, (0,) * n

    def _next(self, i, j):      # the flag looked at after j has been found down
                                # j가 내려간 것을 확인한 다음 살펴볼 플래그
        j += 1
        j += j == i
        return ('C',) if j >= self.n else ('scan', j)

    def step(self, i, loc, mem):
        pc = loc[0]
        if pc in ('R', 'raise'):
            return self._next(i, -1), put(mem, i, 1)
        if pc == 'scan':
            j = loc[1]
            if mem[j]:
                return (('drop', j) if j < i else loc), mem
            return self._next(i, j), mem
        if pc == 'drop':
            return (('wait', loc[1]) if self.wait else ('raise',)), put(mem, i, 0)
        if pc == 'wait':
            return (loc if mem[loc[1]] else ('raise',)), mem
        return ('R',), put(mem, i, 0)                       # C
                                                            # C 단계


class WordFlagsNoWait(WordFlags):
    wait = False


class ByteFlags:
    """One byte per core in one word, one load sees every flag. literal: every contender gives up."""
    literal = False

    def __init__(self, n):
        self.n, self.init = n, (0,) * n

    def step(self, i, loc, mem):
        pc = loc[0]
        if pc in ('R', 'raise'):
            return ('look',), put(mem, i, 1)
        if pc == 'look':
            lower, upper = any(mem[:i]), any(mem[i + 1:])
            if lower or (self.literal and upper):
                return ('drop',), mem
            return (loc if upper else ('C',)), mem
        if pc == 'drop':
            return (('raise',) if self.literal else ('wait',)), put(mem, i, 0)
        if pc == 'wait':
            return (loc if any(mem[:i]) else ('raise',)), mem
        return ('R',), put(mem, i, 0)                       # C
                                                            # C 단계


class Literal(ByteFlags):
    literal = True


class Turn:
    """The turn wrapper of kw_guard_lock() / kw_guard_unlock(). Memory: flags of the inner lock, want[n], turn."""

    def __init__(self, inner):
        self.inner, self.n, self.k = inner, inner.n, len(inner.init)
        self.init = inner.init + (0,) * self.n + (0,)

    def step(self, i, loc, mem):
        n, k, turn, pc = self.n, self.k, self.k + self.n, loc[0]
        if pc == 'R':
            return ('d1',), put(mem, k + i, 1)
        if pc == 'd1':
            return (('in', ('raise',)) if mem[turn] == i else ('d2', mem[turn])), mem
        if pc == 'd2':
            return (('d1',) if mem[k + loc[1]] else ('in', ('raise',))), mem
        if pc == 'in':
            inner, flags = self.inner.step(i, loc[1], mem[:k])
            return (inner if inner == ('C',) else ('in', inner)), flags + mem[k:]
        if pc == 'C':
            return ('x1',), put(mem, k + i, 0)
        if pc == 'x1':
            return ('x2', mem[turn]), mem
        if pc == 'x2':
            return (('x4',) if mem[k + loc[1]] else ('x3', loc[1])), mem
        if pc == 'x3':
            return ('x4',), put(mem, turn, (loc[1] + 1) % n)
        _, flags = self.inner.step(i, ('C',), mem[:k])      # x4: lower the flag
                                                            # x4에서 플래그를 내린다.
        return ('R',), flags + mem[k:]


INSIDE = ('C', 'x1', 'x2', 'x3', 'x4')
ALGOS = {
    'turn': lambda n: Turn(WordFlags(n)), 'asym': WordFlags, 'turn-byte': lambda n: Turn(ByteFlags(n)),
    'asym-byte': ByteFlags, 'literal': Literal, 'asym-nowait': WordFlagsNoWait,
}


def components(nodes, succ):
    """Strongly connected components (Tarjan, iterative)."""
    index, low, stack, on, out = {}, {}, [], set(), []
    for root in nodes:
        if root in index:
            continue
        index[root] = low[root] = len(index)
        stack.append(root)
        on.add(root)
        work = [(root, iter(succ(root)))]
        while work:
            v, it = work[-1]
            for w in it:
                if w not in index:
                    index[w] = low[w] = len(index)
                    stack.append(w)
                    on.add(w)
                    work.append((w, iter(succ(w))))
                    break
                if w in on:
                    low[v] = min(low[v], index[w])
            else:
                work.pop()
                if work:
                    low[work[-1][0]] = min(low[work[-1][0]], low[v])
                if low[v] == index[v]:
                    comp = []
                    while True:
                        w = stack.pop()
                        on.discard(w)
                        comp.append(w)
                        if w == v:
                            break
                    out.append(comp)
    return out


def trying(loc):
    return loc[0] != 'R' and loc[0] not in INSIDE


def explore(a):
    """All reachable states; edges[v] = [(core, state, entered)]; me = mutual exclusion."""
    start = ((('R',),) * a.n, a.init)
    seen, order, edges, me = {start: 0}, [start], [], True
    for locs, mem in order:
        me = me and sum(loc[0] in INSIDE for loc in locs) <= 1
        out = []
        for i in range(a.n):
            loc, m = a.step(i, locs[i], mem)
            s = (put(locs, i, loc), m)
            if s not in seen:
                seen[s] = len(order)
                order.append(s)
            out.append((i, seen[s], loc[0] == 'C' and locs[i][0] != 'C'))
        edges.append(out)
    return order, edges, me


def fair_cycle(a, order, edges, drop, need):
    """Is there a cycle in which every core steps or stays outside, without the entries `drop` names?"""
    def succ(v):
        return [w for i, w, ent in edges[v] if not (ent and drop(i))]
    for comp in components(range(len(edges)), succ):
        members = set(comp)
        if len(comp) == 1 and comp[0] not in succ(comp[0]):
            continue
        steps = {i for v in comp for i, w, ent in edges[v] if w in members and not (ent and drop(i))}
        idle = {i for v in comp for i in range(a.n) if order[v][0][i][0] == 'R'}
        if len(steps | idle) == a.n and need(comp):
            return True
    return False


def bypass(a, order, edges):
    """Most entries of others while one core tries, counted after its first step; None: no bound."""
    worst = 0
    for p in range(a.n):
        states = [v for v in range(len(edges)) if trying(order[v][0][p])]
        inside = set(states)
        succ = {v: [(w, int(ent and i != p)) for i, w, ent in edges[v] if w in inside] for v in states}
        comps = components(states, lambda v: [w for w, _ in succ[v]])
        number = {v: k for k, comp in enumerate(comps) for v in comp}
        best = [0] * len(comps)
        for k, comp in enumerate(comps):                    # sinks come first
                                                            # 나가는 간선이 없는 쪽부터 처리한다.
            for v in comp:
                for w, count in succ[v]:
                    if number[w] == k:
                        if count:
                            return None
                    else:
                        best[k] = max(best[k], best[number[w]] + count)
        worst = max([worst] + best)
    return worst


def lockstep(a):
    """Every core makes one step per tick. Livelock for how many fixed orders; for an order chosen anew per tick."""
    perms = list(itertools.permutations(range(a.n)))

    def livelock(orders):
        start = ((('R',),) * a.n, a.init)
        seen, order, edges = {start: 0}, [start], []
        for state in order:
            out = set()
            for perm in orders:
                locs, mem = state
                entered = False
                for i in perm:
                    loc, mem = a.step(i, locs[i], mem)
                    entered |= loc[0] == 'C' and locs[i][0] != 'C'
                    locs = put(locs, i, loc)
                s = (locs, mem)
                if s not in seen:
                    seen[s] = len(order)
                    order.append(s)
                out.add((seen[s], entered))
            edges.append(out)

        def succ(v):
            return [w for w, entered in edges[v] if not entered]
        return any((len(c) > 1 or c[0] in succ(c[0])) and any(trying(loc) for loc in order[c[0]][0])
                   for c in components(range(len(edges)), succ))
    return sum(livelock([p]) for p in perms), len(perms), int(livelock(perms))


def check(name, n):
    a = ALGOS[name](n)
    order, edges, me = explore(a)
    df = not fair_cycle(a, order, edges, lambda i: True, lambda c: any(trying(loc) for loc in order[c[0]][0]))
    sf = ''.join('0' if fair_cycle(a, order, edges, lambda i, p=p: i == p, lambda c, p=p: all(trying(order[v][0][p]) for v in c))
                 else '1' for p in range(n))
    bb = bypass(a, order, edges) if df else None
    fixed, perms, any_order = lockstep(a)
    return (f'algo={name} n={n} states={len(order)} me={int(me)} df={int(df)} sf={sf} '
            f'bb={"inf" if bb is None else bb} ll_fixed={fixed}/{perms} ll_any={any_order}')


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('--algo', default=','.join(ALGOS))
    p.add_argument('--cores', default='2,3,4')
    p.add_argument('--expect', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), 'kwlockmc.expect'))
    p.add_argument('--print', action='store_true', help='only print, compare with nothing')
    a = p.parse_args()
    algos, cores = a.algo.split(','), [int(c) for c in a.cores.split(',')]
    if not set(algos) <= set(ALGOS) or not set(cores) <= {2, 3, 4}:
        p.error('unknown algorithm, or a number of cores that is not 2, 3 or 4')
    want = set()
    if not a.print:
        with open(a.expect, encoding='ascii') as f:
            want = set(f.read().splitlines())
    failed = 0
    for name in algos:
        for n in cores:
            line = check(name, n)
            good = a.print or line in want
            failed += not good
            print(line if good else line + '   NOT AS EXPECTED', flush=True)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())

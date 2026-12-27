#!/usr/bin/env python3
"""Every interleaving of the two paths of drivers/serial/serial_core.c that wait, as a model.

One step is one hold of the port lock, one semaphore or one mutex operation. A final state in which somebody still waits,
or bytes are left that nobody will be told about, is a lost wake-up.

transmit  Writers (kw_serial_write()) put into the ring under the port lock; one that finds it full takes tx_lock, sets
          tx_wait when its put stored nothing and waits for tx_sem. The handler (kw_serial_tx_service()) empties the ring and
          gives the token when half of it is free. kw_serial_port_stop() gives the token once and passes through tx_lock. A
          writer that holds no mutex may be killed at any moment.
receive   The handler (kw_serial_rx_service()) stores a burst, then gives rx_sem; readers (kw_serial_read()) look under the
          lock and wait. A reader takes what fits its buffer; one that has used up the token hands it on after a stop, and
          when it leaves bytes behind. Then it calls again, or not.

No configuration may get stuck. Then the same with each of the mistakes in DEFECTS planted: the model must find it.
"""
import sys

DEFECTS = ('', 'the service gives only when the ring is empty and forgets the flag',
           'stop gives no token', 'a stopped reader does not hand the token on',
           'the handler gives only when the ring was empty before the burst, seen before it took the lock',
           'a reader that leaves bytes behind does not hand the token on')


def explore(start, steps, stuck_if):
    """(number of states, number of final states for which stuck_if() holds)"""
    seen, stack, stuck = {start}, [start], 0
    while stack:
        s = stack.pop()
        following = list(steps(s))
        if not following and stuck_if(s):
            stuck += 1
        for t in following:
            if t not in seen:
                seen.add(t)
                stack.append(t)
    return len(seen), stuck


# States of a writer
# 쓰기 스레드의 상태
FAST, WANT_LOCK, PUT, WAIT, UNLOCK, GONE = range(6)


def transmit(length, size, burst, writers, stop, kill, defect):
    half = size // 2

    def steps(s):
        ring, done, wait, irq, sem, owner, pcs, handler, wake, stopped, kills = s
        for i, pc in enumerate(pcs):
            def to(p):
                return pcs[:i] + (p,) + pcs[i + 1:]

            def more(n):
                return done[:i] + (done[i] + n,) + done[i + 1:]
            n = min(length - done[i], burst, size - ring)
            end = done[i] + n == length
            if pc == FAST:
                if stopped:
                    yield ring, done, wait, irq, sem, owner, to(GONE), handler, wake, stopped, kills
                else:
                    then = GONE if end else WANT_LOCK if n == 0 else FAST
                    yield ring + n, more(n), wait, 1, sem, owner, to(then), handler, wake, stopped, kills
            elif pc == WANT_LOCK and owner < 0:
                yield ring, done, wait, irq, sem, i, to(PUT), handler, wake, stopped, kills
            elif pc == PUT:
                if stopped:
                    yield ring, done, wait, irq, sem, owner, to(UNLOCK), handler, wake, stopped, kills
                else:
                    then = UNLOCK if end else WAIT if n == 0 else PUT
                    yield ring + n, more(n), int(n == 0), 1, sem, owner, to(then), handler, wake, stopped, kills
            elif pc == WAIT and sem:
                yield ring, done, wait, irq, 0, owner, to(PUT), handler, wake, stopped, kills
            elif pc == UNLOCK:
                yield ring, done, wait, irq, sem, -1, to(GONE), handler, wake, stopped, kills
            if kill and kills == 0 and pc in (FAST, WANT_LOCK):
                yield ring, done, wait, irq, sem, owner, to(GONE), handler, wake, stopped, 1
        if handler == 0 and irq and not stopped:
            yield ring, done, wait, irq, sem, owner, pcs, 1, 0, stopped, kills
        elif handler == 1:
            left = ring - min(ring, burst)
            woken = wait != 0 and left <= (0 if defect == 1 else half)
            flag = 0 if woken or defect == 1 else wait
            yield left, done, flag, irq if left else 0, sem, owner, pcs, 2, int(woken), stopped, kills
        elif handler == 2:
            yield ring, done, wait, irq, 1 if wake else sem, owner, pcs, 0, 0, stopped, kills
        if stop and stopped == 0 and handler == 0:
            yield ring, done, wait, 0, sem, owner, pcs, handler, wake, 1, kills
        elif stopped == 1:
            yield ring, done, wait, irq, sem if defect == 2 else 1, owner, pcs, handler, wake, 2, kills
        elif stopped == 2 and owner < 0:
            yield ring, done, wait, irq, sem, owner, pcs, handler, wake, 3, kills

    return explore((0, (0,) * writers, 0, 0, 0, -1, (FAST,) * writers, 0, 0, 0, 0), steps,
                   lambda s: any(pc != GONE for pc in s[6]) or (stop and s[9] != 3))


# States of a reader: 0 looks at the ring for the first time, 1 waits for the token, 2 looks with a token, 3 hands it on
# after a stop, 4 hands it on behind a successful read
# 읽기 스레드의 상태다. 0은 처음 링 버퍼 확인, 1은 토큰 대기, 2는 토큰을 갖고 확인, 3은 정지 후 토큰 전달, 4는 읽기 성공 후 토큰
# 전달이다.
def receive(length, burst, readers, room, once, stop, defect):
    back = GONE if once else 0

    def steps(s):
        ring, sem, fed, handler, seen, pcs, stopped = s
        if handler == 0 and fed < length and not stopped:
            yield ring, sem, fed, 1, int(ring == 0), pcs, stopped               # entered; `seen`: what defect 4 looks at
                # 진입했다. seen은 결함 4가 확인하는 값이다.
        elif handler == 1:
            n = min(burst, length - fed)
            yield ring + n, sem, fed + n, 2, seen, pcs, stopped
        elif handler == 2:
            yield ring, sem if defect == 4 and not seen else 1, fed, 0, 0, pcs, stopped
        for i, pc in enumerate(pcs):
            def to(p):
                return pcs[:i] + (p,) + pcs[i + 1:]
            if pc in (0, 2):
                if stopped:
                    then = 3 if pc == 2 and defect != 3 else GONE
                    yield ring, sem, fed, handler, seen, to(then), stopped
                elif ring:
                    left = max(ring - room, 0)
                    then = 4 if pc == 2 and left and defect != 5 else back
                    yield left, sem, fed, handler, seen, to(then), stopped
                else:
                    yield ring, sem, fed, handler, seen, to(1), stopped
            elif pc == 1 and sem:
                yield ring, 0, fed, handler, seen, to(2), stopped
            elif pc in (3, 4):
                yield ring, 1, fed, handler, seen, to(GONE if pc == 3 else back), stopped
        if stop and stopped == 0 and handler == 0:
            yield ring, sem, fed, handler, seen, pcs, 1
        elif stopped == 1:
            yield ring, 1, fed, handler, seen, pcs, 2

    if stop:
        return explore((0, 0, 0, 0, 0, (0,) * readers, 0), steps, lambda s: any(pc != GONE for pc in s[5]))
    return explore((0, 0, 0, 0, 0, (0,) * readers, 0), steps, lambda s: s[0] > 0 and 1 in s[5])


def run(defect):
    """(configurations, states, stuck states)"""
    n = states = stuck = 0
    todo = [('transmit: %d bytes each, ring %d, burst %d, %d writers, stop %d, kill %d', transmit, size + (writers, stop, kill))
            for size in ((6, 4, 2), (6, 4, 4), (5, 2, 2), (9, 8, 4)) for writers in (1, 2, 3)
            for stop in (0, 1) for kill in (0, 1)]
    todo += [('receive: %d bytes, burst %d, %d readers that take %d, once %d, stop %d', receive, size + (room, once, stop))
             for size in ((4, 1, 1), (6, 3, 1), (6, 2, 2), (8, 2, 2), (5, 1, 3), (6, 2, 3)) for room in (1, 2, 8)
             for once in (0, 1) for stop in (0, 1)]
    for text, model, args in todo:
        a, b = model(*args, defect)
        n, states, stuck = n + 1, states + a, stuck + b
        if b and not defect:
            print(text % args + f': {b} stuck states')
    return n, states, stuck


def main():
    n, states, stuck = run(0)
    print(f'{n} configurations, {states} states, {stuck} stuck')
    failed = stuck != 0
    for defect in range(1, len(DEFECTS)):
        found = run(defect)[2]
        print(f'planted: {DEFECTS[defect]}: {found} stuck')
        failed = failed or found == 0
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""Triggers (kernel/kw_trig.c) in time, as machine code on scripts/kwemu. No chip was used.

  run_trig.py cost STUB FIRMWARE [--table]
  run_trig.py rate STUB FIRMWARE [--hz N] [--jitter N] [--seed N] [--table]

cost: firmware tests/target/trig/cost.c. How long interrupts are masked in the calls that post, take back and commit, and in
      kw_trig_fire(), for 1 to 255 jobs; and what a frame costs besides the functions that it calls. What must hold:
        - FLAT: the time does not depend on how many jobs stand in the line;
        - WALK: it grows by the same number of cycles for every job, and by at most that of LIMITS;
        - closing a frame costs the same for every length of the line, and grows evenly with the jobs of the frame; so does
          all the work of the frame;
        - the longest stretch of all with 64 and with 255 jobs, and the work of the kernel in the frame of EXAMPLE, are at most
          those of LIMITS.
rate: firmware tests/target/trig/rate.c. Raises the line of the source --hz times in a second of the clock of the CPU
      (default 240; --jitter: each time up to that many cycles later) until the firmware ends. It checks itself that no frame
      has missed anything. Here: every frame starts before the next is due.

The cycles are those of scripts/kwemu with zero wait states. For the Cortex-M3 every load and store counts as in the table
of its manual, mostly an upper bound, and the refill behind a taken branch is an estimate (head of scripts/kwemu/thumb2.py).

Exit status: 0 good, 1 bad."""
import argparse
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, 'kernel'))
from kwrun import Board, EmuError, Image, verdict                               # noqa: E402

SMALL, LARGE = 64, 255                                                          # jobs: the usual max_jobs and the largest one
    # 작업 수는 일반적인 max_jobs와 가장 큰 값을 쓴다.
FLAT = ('post, last', 'post, next frame', 'cancel, last', 'cancel, next frame')
WALK = ('post, before the last', 'post, repeated', 'post, full frame', 'post, first of a full frame',
        'post, repeated, full frame', 'post, repeated, soft stage of now')
FIRES = ('fire, once', 'fire, once, SOFT', 'fire, attached')
# CPU: cycles with interrupts masked at most: any FLAT call; per job in a WALK; per job in the closing of a frame; per job in
# the whole frame, masked or not; anything at all with 64 and with 255 jobs. And the cycles of the kernel in both stages of
# EXAMPLE. 5 % above the measurement with
# arm-none-eabi-gcc 13.3.1, -Os.
# CPU별 최대 사이클 수다. 인터럽트를 마스킹한 구간은 각 FLAT 호출, WALK의 작업당, 프레임 종료 시 작업당으로 잰다. 프레임 전체의
# 작업당 비용은 마스킹 여부와 관계없이 잰다. 작업 64개와 255개일 때의 전체 최댓값과 EXAMPLE 두 단계에서 커널이 쓰는 사이클 수도
# 둔다. arm-none-eabi-gcc 13.3.1, -Os로 측정한 값보다 5% 높다.
LIMITS = {'cortex-m3': (331, 65, 78, 465, 5060, 19900, 5860), 'cortex-m0': (446, 88, 106, 600, 6880, 27100, 7330)}
EXAMPLE = 'example, list and jobs'                              # 3 ISR, 5 SOFT, a thread, a work item, 10 attached jobs
                                                                # ISR 3개, SOFT 5개, 스레드 하나, 작업 항목 하나로 연결된 작업은
                                                                # 10개다.
# For --table: what the design assumed for a Cortex-M3 before there was code.
# --table용으로 코드 작성 전 설계에서 가정한 Cortex-M3 수치다.
ESTIMATES = {'post, last': '50', 'cancel, last': '40', 'post, before the last': '50 + 8 to 10 per job',
             'post, repeated': '50 + 8 to 10 per job', 'fire, once': 'closing 60 to 90 + 12 per job',
             'example, list': '250 to 400 in both stages', EXAMPLE: '950 to 1300 in both stages'}
OTHERS = ('kw_sem_give', 'kw_work_submit', 'kw_thread_notify')                  # called by a frame, with a price of their own
    # 프레임에서 호출하며 별도 비용이 든다.


def text_at(m, addr):
    out = bytearray()
    while (byte := m.read8(addr + len(out))) != 0:
        out.append(byte)
    return out.decode()


class Follower:
    """Follows the only core. Between mark_on() and mark_off(): the stretches with interrupts masked, and the cycles of
    kw_trig_fire() and of the soft stage without those of the functions of the jobs and of OTHERS."""

    def __init__(self, m):
        self.m, self.cpu, fw = m, m.cores[0], m.fw
        self.on, self.off = fw.symbol('mark_on') & ~1, fw.symbol('mark_off') & ~1
        self.stages = {fw.symbol('kw_trig_fire') & ~1: 'fire', fw.symbol('kw_trig_soft_run') & ~1: 'soft'}
        self.foreign = {a & ~1 for n, a in fw.symbols.items() if a & 1 and (n.startswith('fn_') or n in OTHERS)}
        self.rows, self.row = {}, None
        self.stage = self.away = None                           # (name, return address) and the return address of a callee
                                                                # (이름, 반환 주소)와 호출받은 함수의 반환 주소
        self.since = None                                       # interrupts are masked
                                                                # 인터럽트가 마스킹돼 있다.
        self.last = 0
        m.trace = self.hook

    def masked(self):
        return bool(self.cpu.primask or getattr(self.cpu, 'basepri', 0))

    def hook(self, _core, pc, _text):
        cpu, now, row = self.cpu, self.cpu.cycles, self.row
        if row is not None:
            if self.stage is not None and self.away is None:    # the cycles of the instruction before this one
                                                                # 직전 명령의 사이클 수
                row[self.stage[0]] += now - self.last
            if self.away == pc:
                self.away = None
            if self.stage is not None and (self.stage[1] == pc or not cpu.xpsr & 0x1FF):   # it may be the end of the handler, too
                # 핸들러가 끝나는 지점일 수도 있다.
                self.stage = self.away = None
            if self.stage is None and pc in self.stages:
                self.stage = self.stages[pc], cpu.regs[14] & ~1
            elif self.stage is not None and self.away is None and pc in self.foreign:
                self.away = cpu.regs[14] & ~1
            masked = self.masked()
            if masked and self.since is None:
                self.since = now
            elif not masked and self.since is not None:
                row['masked'].append((now - self.since, self.stage[0] if self.stage else 'call'))
                self.since = None
        self.last = now
        if pc == self.on:
            what, line, more = cpu.regs[:3]
            self.row = self.rows[text_at(self.m, what), line, more] = {'fire': 0, 'soft': 0, 'masked': []}
            self.since = now if self.masked() else None         # a handler with a priority of its own does not mask
                                                                # 자체 우선순위가 있는 핸들러는 마스킹하지 않는다.
        elif pc == self.off:
            self.row = None


def longest(row, stage=None):
    return max((c for c, s in row['masked'] if stage in (None, s)), default=0)


def closing(row):
    """The first hold of the lock in kw_trig_fire()."""
    return next(c for c, s in row['masked'] if s == 'fire')


def steps(points):
    """[(jobs, cycles)] -> the cycles per job between two neighbours"""
    return [(b[1] - a[1]) / (b[0] - a[0]) for a, b in zip(points, points[1:])]


def cost(a):
    image = Image(a.firmware)
    m = Board(a.stub, image, schedule='cycles')
    f = Follower(m)
    why = m.run(80_000_000)
    if why != 'exit' or m.exit_code != 0:
        return verdict(False, f'{image.name}: {why}, exit code {m.exit_code}, line {m.var("failed_at")} of cost.c')
    rows, bad = f.rows, []
    names = list(dict.fromkeys(n for n, _, _ in rows))
    flat, walk, close, job, small, large, both = LIMITS[m.cpu]

    def even(what, points, limit):
        """From 16 jobs on, the time grows along a straight line: below, the branches of the first and the last job show."""
        s = steps([p for p in sorted(points) if p[0] >= 15])
        if max(s) - min(s) > 0.02 * max(s):
            bad.append(f'{what}: the cycles per job are not even: {[round(x, 2) for x in s]}')
        if max(s) > limit:
            bad.append(f'{what}: {max(s):.1f} cycles per job, at most {limit}')
        return max(s)

    slopes = {}
    for name in FLAT:
        have = {line: longest(r) for (n, line, _), r in rows.items() if n == name}
        if len(have) != 5 or len(set(have.values())) != 1 or max(have.values()) > flat:
            bad.append(f'{name}: masked for {have} cycles with that many jobs in the line; expected one number, at most {flat}')
    for name in WALK:
        points = [(line, longest(r)) for (n, line, _), r in rows.items() if n == name]
        slopes[name] = even(name, points, walk)
    for name in FIRES:
        have = {(line, due): closing(r) for (n, line, due), r in rows.items() if n == name}
        for due in sorted({d for _, d in have}):
            seen = {line: c for (line, d), c in have.items() if d == due and line > d}
            if len(set(seen.values())) > 1:
                bad.append(f'{name}: closing a frame with {due} jobs depends on the length of the line: {seen}')
        slopes[name] = even(name + ', closing', [(due, c) for (line, due), c in have.items() if line == LARGE], close)
        work = [(due, r['fire'] + r['soft']) for (n, line, due), r in rows.items() if n == name and line == LARGE > due]
        slopes[name + ', all'] = even(name + ', all', work, job)
    tops = {}
    for total, limit in ((SMALL, small), (LARGE, large)):
        # A row with `line` jobs in it and one more, or with `more` in a bundle; the jobs of a fire are in the line.
        # 라인에 작업 line개와 추가 작업 하나가 있거나 묶음에 more개가 있는 행이다. fire로 실행하는 작업은 라인에 속한다.
        fit = {k: longest(r) for k, r in rows.items() if (k[1] if k[0].startswith('fire') else k[1] + k[2]) <= total}
        key = max(fit, key=fit.get)
        tops[total] = f'{fit[key]} ({key[0]}, {key[1]} in the line, {key[2]})'
        if fit[key] > limit:
            bad.append(f'{key}: masked for {fit[key]} cycles, at most {limit} with {total} jobs')
    work = next(r['fire'] + r['soft'] for (n, _, _), r in rows.items() if n == EXAMPLE)
    if work > both:
        bad.append(f'{EXAMPLE}: {work} cycles of the kernel, at most {both}')
    if a.table:
        for name in names:
            print(name + (f'   [estimated: {ESTIMATES[name]}]' if name in ESTIMATES else ''))
            for (n, line, more), r in rows.items():
                if n == name:
                    print(f'  {line:3d} in the line, {more:3d}: longest {longest(r):5d}' +
                          (f', closing {closing(r):5d}, kernel in fire {r["fire"]:6d}, in the soft stage {r["soft"]:6d}'
                           if r['fire'] and 'post' not in name else ''))
        for name, s in slopes.items():
            print(f'{name}: {s:.2f} cycles per job')
    return verdict(not bad, f'{image.name}: {m.cpu}, {len(rows)} rows; masked at most ' +
                   ', '.join(f'{t} with {n} jobs' for n, t in tops.items()), bad)


def rate(a):
    image = Image(a.firmware)
    m = Board(a.stub, image, schedule='cycles')
    period, rnd = image.options['CPU_HZ'] // a.hz, random.Random(a.seed)
    cpu, line, fire = m.cores[0], image.facts['KW_DT_SOURCE_IRQ'], m.fw.symbol('kw_trig_fire') & ~1
    due, delays, masks, state = [], [], [0], [None]

    def pend():
        due.append(cpu.cycles)
        cpu.set_pending(line)

    def tick(at):
        m.at(at + rnd.randrange(a.jitter + 1), pend)
        m.at(at + period, lambda: tick(at + period))

    def hook(_core, pc, _text):
        masked = cpu.primask or getattr(cpu, 'basepri', 0)
        if masked and state[0] is None:
            state[0] = cpu.cycles
        elif not masked and state[0] is not None:
            masks[0] = max(masks[0], cpu.cycles - state[0])
            state[0] = None
        if pc == fire:
            delays.append(cpu.cycles - due[-1])

    try:
        while m.var('ready') != 1:                              # the start code clears .bss
                                                                # 시작 코드가 .bss를 지운다.
            if m.run(5000) != 'max_steps' or m.steps > 2_000_000:
                raise EmuError(f'the firmware does not start: exit code {m.exit_code}')
        m.trace = hook
        tick(m.steps + period)
        why = m.run(1200 * period)
    except EmuError as e:
        return verdict(False, f'{image.name}: {str(e)[:1500]}')
    names = ('frames', 'reports', 'high_runs', 'work_runs', 'posted', 'once_runs', 'taken_back', 'isr_max', 'soft_end_max')
    seen = {n: m.var(n) for n in names}
    bad = []
    if len(delays) != seen['frames'] or max(delays, default=period) >= period:        # the last ones find the line off
        # 마지막 작업들은 라인이 꺼진 것을 확인한다.
        bad.append(f'{len(due)} frames were due, {len(delays)} have started, the latest {max(delays, default=0)} cycles late')
    if m.exit_code != 0:
        bad.append(f'exit code {m.exit_code}, line {m.var("failed_at")} of rate.c')
    return verdict(why == 'exit' and not bad, f'{image.name}: {m.cpu}, {a.hz} Hz, {period} cycles per frame, {why}; '
                   f'line to kw_trig_fire() {min(delays, default=0)} to {max(delays, default=0)} cycles, interrupts masked for at most '
                   f'{masks[0]}; ' + ', '.join(f'{n} = {v}' for n, v in seen.items()), bad)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('kind', choices=('cost', 'rate'))
    p.add_argument('stub')
    p.add_argument('firmware')
    p.add_argument('--table', action='store_true')
    p.add_argument('--hz', type=int, default=240)
    p.add_argument('--jitter', type=int, default=0)
    p.add_argument('--seed', type=int, default=1)
    a = p.parse_args()
    return (cost if a.kind == 'cost' else rate)(a)


if __name__ == '__main__':
    sys.exit(main())

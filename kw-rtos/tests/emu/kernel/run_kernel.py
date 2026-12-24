#!/usr/bin/env python3
"""Runs the whole-kernel test (tests/target/kernel/app.c) from reset, through the stub.

  plain        as after power-on: RAM is random (0xA5)
  stale_go     the shared block of an earlier boot: relay word, GO, SEEN and an entry that leads nowhere
  stale_stop   another one: STOP without an answer
  late         the other cores leave reset long after core 0, with the stale block of stale_go
  absent       core 1 never leaves reset, with the stale block of stale_go
  direct       no stub: every core starts at the image and waits in its kw_arch_park (needs VTOR)

The device line is pended every 700 steps. Exit status 0 iff the firmware ended with exit code 0, exactly the expected
cores were started, every other core is still parked and no handler or idle stack was used by more than 75 %."""
import argparse
import sys

from kwrun import EmuError, GO, SEEN, STOP, TEST_LINE, Board, Image, verdict

LINE_GAP = 700


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('stub')
    p.add_argument('firmware')
    p.add_argument('--schedule', choices=('lockstep', 'cycles', 'random'), default='lockstep')
    p.add_argument('--seed', type=int, default=1)
    p.add_argument('--scenario', choices=('plain', 'stale_go', 'stale_stop', 'late', 'absent', 'direct'), default='plain')
    p.add_argument('--cores', type=int, help='cores of the chip; default: as many as the devicetree of the image has')
    p.add_argument('--ack', action='store_true', help='the interrupt between cores has to be acknowledged (KW_SOC_EMU_IPI_ACK)')
    p.add_argument('--steps', type=int, default=60_000_000)
    a = p.parse_args()
    image = Image(a.firmware)
    m = Board(a.stub, image, a.cores, a.schedule, a.seed, direct=a.scenario == 'direct', acknowledge=a.ack)
    others = range(1, len(m.cores))
    if a.scenario in ('stale_go', 'late', 'absent'):
        m.write32(m.share, image.facts['KW_DT_CODE_RAM_BASE'])
        for c in others:
            for word, value in enumerate((GO, SEEN, 0xBAD0BAD1)):
                m.gate(c, word, value)
    if a.scenario == 'stale_stop':
        for c in others:
            m.gate(c, 0, STOP)
            m.gate(c, 1, 0)
    expected = sum(1 << c for c in range(min(image.cores, len(m.cores))))
    if a.scenario == 'late':
        def wake():
            for c in others:
                m.cores[c].halted = False
        for c in others:
            m.cores[c].halted = True
        m.at(20_000, wake)
    if a.scenario == 'absent':
        m.cores[1].halted = True
        expected &= ~2

    def pend():
        m.cores[0].set_pending(TEST_LINE)
        m.at(m.steps + LINE_GAP, pend)
    m.at(2000, pend)
    text = f'{image.name}: {image.cores} of {len(m.cores)} cores, {a.schedule}, seed {a.seed}, {a.scenario}'
    try:
        why = m.run(a.steps)
    except EmuError as e:
        return verdict(False, f'{text}: {str(e)[:1800]}')
    started = m.var('started')
    use = ', '.join(f'{name} {max(u for u, _ in v)}' for name, v in m.stack_use().items())
    return verdict(why == 'exit' and m.exit_code == 0 and started == expected,
                   f'{text}: {why}, exit code {m.exit_code if m.exit_code is None else hex(m.exit_code)}, {m.steps} steps, '
                   f'started {started:#x}, stage {m.var("stage")}, {m.var("lines_seen")} lines; most stack used: {use}',
                   m.problems(expected))


if __name__ == '__main__':
    sys.exit(main())

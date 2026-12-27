#!/usr/bin/env python3
"""run_guard.py STUB FIRMWARE: the stack guard on simulated Cortex-M0+ cores with an MPU (tests/target/kernel/guard.c).

A thread runs into the guard five times. Exit status 0 iff every one was reported as an overflow, with a stack pointer not
far above the bottom of that stack, the thread was removed and the firmware went on to its end."""
import sys

from kwrun import Board, Image, verdict

# The guard ends at most 4 + 31 + 32 bytes above the bottom, and a push that meets it is one of 5 registers or the frame of
# an exception with its pad word.
# 가드의 끝은 바닥에서 최대 4 + 31 + 32바이트 위다. 가드에 닿는 push는 레지스터 5개 또는 패딩 워드를 포함한 예외 프레임이다.
HIGHEST = 67 + 36


def main(stub, firmware):
    image = Image(firmware)
    m = Board(stub, image)
    why = m.run(3_000_000)
    faults, overflows, saved, resumed, highest = map(m.var, ('faults', 'overflows', 'saved', 'resumed', 'highest'))
    good = (why == 'exit' and m.exit_code == 0 and faults == overflows == resumed == 5 and saved == 0 and
            0 < highest <= HIGHEST)
    return verdict(good, f'{image.name}: {len(m.cores)} cores: {why}, exit code {m.exit_code}, {faults} faults, {overflows} '
                         f'reported as overflow, stack pointer at most {highest} bytes above the bottom',
                   m.problems((1 << image.cores) - 1))


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:]))

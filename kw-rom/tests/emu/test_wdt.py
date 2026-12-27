#!/usr/bin/env python3
"""kw-rom: the ROM serves a watchdog in time, and starts one only for a requested trial (machine code on the simulator).

usage: test_wdt.py rom_wdt.elf numbers.txt image.bin

rom_wdt.elf is the ROM under test plus the watchdog driver of wdt/: the reference chips have no watchdog, since its IP is
unknown. The scenarios are those of the other tests; they check flag 2 of the information block against the
model and let every trial end by the watchdog."""
from bench import Bench, main
from test_boot import cold_start, cost_of_a_byte, fall_back, warm_reset
from test_stream import stream

PERIOD_MS = 50                          # the shortest watchdog that the ROM promises to serve from reset on
                                        # ROM이 리셋 시점부터 갱신할 수 있다고 보장하는 가장 짧은 watchdog 주기
MARGIN = 2                              # it is served at least twice in that time
                                        # 그 시간 동안 최소 두 번 갱신한다


def watchdog(b):
    """S10: S1, S4, S5, S6 and S8 with a watchdog that only a trial starts, and with one of 50 ms that runs from reset."""
    longest, kicks = 0, 0
    for options in ({'with_wdt': True}, {'wdt_ms': PERIOD_MS}):
        bench = Bench(b.rom, b.chip, b.make.code, **options)
        for scenario in (cold_start, warm_reset, fall_back, stream):
            scenario(bench)             # a watchdog that fires ends rig.boot() with an error
                                        # watchdog이 발동하면 rig.boot()가 오류로 끝난다
        if 'wdt_ms' in options:
            cost_of_a_byte(bench)       # the longest CRC
                                        # 가장 긴 CRC 계산
            longest = max(rig.wdt.longest for rig in bench.rigs) * 1000 / b.chip.KW_DT_RESET_HZ
            kicks = sum(rig.wdt.kicks for rig in bench.rigs)
    if not kicks:
        raise AssertionError('nobody served the watchdog: is this the ROM with the driver?')
    if longest > PERIOD_MS / MARGIN:
        raise AssertionError('%.1f ms without service of the watchdog' % longest)
    return 'S1, S4, S5, S6, S8: served %d times, at least every %.1f ms of %d' % (kicks, longest, PERIOD_MS)


if __name__ == '__main__':
    main(__doc__, watchdog)

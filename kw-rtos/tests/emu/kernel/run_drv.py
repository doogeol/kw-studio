#!/usr/bin/env python3
"""The drivers of clock, UART, SPI, flash, timer, watchdog and DMA as machine code: firmware tests/target/drv, or the sample
samples/two_users, on scripts/kwemu with the C models of the devices (drv_hw.py) as the hardware.

  run_drv.py STUB FIRMWARE [--out DIR] [--schedule S] [--cc COMPILER] [--handler N] [--stack N] [--records N] [--fault deaf|removed]

The firmware tests what it gets; this program is the other end of the line and looks at what the chips, the gates of the clocks
and the watchdog hold. --fault: a negative control, the run must fail: `deaf`: nobody answers on the line; `removed`: the chip is
gone after the start. Exit status: 0 good, 1 bad, 77 no compiler for the models."""
import argparse
import os
import re
import sys

from drv_hw import DrvHw, Image, library
from kwrun import Board, EmuError, verdict
from run_stack import Follower

sys.path.append(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import ratchet                                                                  # noqa: E402

START, CLOCK, LINES, ECHO, BUS, FLASH, TIME, COPY, ASLEEP, AWAKE = range(10)            # enum of tests/target/drv/app.c
    # tests/target/drv/app.c의 열거형
LINES_EACH, ECHO_BYTES, PLACE, LENGTH, OTHERS = 12, 240, 0x30F5, 300, 0x8000
OPEN = 1 << 1 | 1 << 2 | 1 << 3 | 1 << 4 | 1 << 5 | 1 << 6                              # gates of the devices of devices.dtsi
    # devices.dtsi에 있는 장치의 게이트
OWN = 1 << 7                                                                            # clock 7, which the program enables
    # 프로그램이 활성화하는 클록 7
DATA = 0x100000                                                                         # partition nor-data
    # nor-data 파티션
SLICE, TICK = 256, 32                                                                   # steps of a turn, between two ticks
    # 두 틱 사이 한 차례에 실행할 단계 수


def pattern(n, seed):
    return bytes((i * 7 + (i >> 8) * 13 + seed) & 0xFF for i in range(n))


class Run:
    def __init__(self, a, image, lib):
        self.a, self.image = a, image
        self.m = Board(a.stub, image, schedule=a.schedule)
        self.hw = DrvHw(self.m, image, lib)
        self.follower = Follower(self.m, self.m.fw.symbol('kw_arch_hstack') + image.options['HANDLER_STACK_SIZE'])
        self.problems = []
        if self.m.run(100_000, until=self.m.fw.symbol('main')) != 'until':                # before it the variables hold anything
            # 그전에는 변수에 아무 값이나 들어 있을 수 있다.
            raise EmuError('the firmware has not come to main()')

    def turn(self):
        """One slice. True: the program has ended by itself, without an error."""
        why = self.hw.sim.run(SLICE, TICK)
        if why == 'exit':
            if self.m.exit_code == 0:
                return True
            line = self.m.exit_code - 0x100
            raise EmuError(f'exit code {self.m.exit_code:#x} (line {line} of the program?); {self.hw.sim.violations[:3]}')
        if why != 'max_steps':
            raise EmuError(f'{why}; {self.hw.sim.violations[:3]}')
        return False

    def until(self, condition, what, turns=40_000):
        for _ in range(turns):
            if condition():
                return
            if self.turn():
                raise EmuError(f'the program has ended before {what}')
        raise EmuError(f'waited in vain for {what}: {[self.m.symbolize(c.pc) for c in self.m.cores]}; {self.hw.sim.violations[:3]}')

    def expect(self, good, text):
        if not good:
            self.problems.append(text)

    # ---- tests/target/drv/app.c ---------------------------------------------------------------------------------------------
    # ---- tests/target/drv/app.c 테스트
    def app(self):
        m, hw = self.m, self.hw
        stage = lambda: m.var('stage')                                                  # noqa: E731
        self.until(lambda: stage() >= LINES, 'the start of the devices')
        self.expect(hw.gates() == OPEN | OWN, f'gates {hw.gates():#x} behind the start, expected {OPEN | OWN:#x}')
        if self.a.fault == 'removed':
            for chip in hw.nor:
                hw.lib.drv_hw_nor_remove(chip)
        self.until(lambda: stage() == ECHO, 'the lines of two threads')
        lines = hw.text().decode('latin-1').split('\n')
        want = {f'{who} {i:02d} abcdefghijklmn' for who in 'ab' for i in range(LINES_EACH)}
        self.expect(lines[-1] == '' and set(lines[:-1]) == want and len(lines) == len(want) + 1, f'lines on the UART: {lines[:30]}')
        for who in 'ab':
            self.expect([x for x in lines if x.startswith(who)] == sorted(x for x in want if x.startswith(who)),
                        f'the lines of thread {who} are not in their order')
        sent, data, before = 0, pattern(ECHO_BYTES, 3), len(hw.text())

        def talk():
            nonlocal sent
            if self.a.fault != 'deaf' and sent - (len(hw.text()) - before) < 40:       # the ring of the port has 64 places
                # 포트의 링에 자리가 64개 있다.
                sent += hw.feed(data[sent:sent + 8])
            return stage() > ECHO
        self.until(talk, 'the end of the echo')
        self.expect(hw.text()[before:] == bytes(b ^ 0xFF for b in data), 'the echo differs')

        def asleep():
            # The timer counts each new MATCH, including forced ones. The same event must not deliver a callback twice.
            # 강제로 발생시킨 MATCH도 모델이 센다. 한 이벤트에서 콜백이 두 번 실행되면 안 된다.
            state = stage()
            if state == TIME:
                callbacks, matches = m.var('periods'), hw.lib.drv_hw_timer_matches(hw.timer)
                if callbacks > matches:
                    raise EmuError(f'TIM0 callbacks {callbacks} exceed matches {matches}')
            return state == ASLEEP

        self.until(asleep, 'the suspended devices', turns=200_000)
        # Clock 7 stays on, and all others are off, because every user has given back what it took.
        # 사용자가 모두 빌려 간 것을 반납했으므로 클록 7만 켜져 있고 나머지는 모두 꺼져 있다.
        self.expect(hw.gates() == OWN, f'gates {hw.gates():#x} while all devices are suspended, expected {OWN:#x}')
        for chip in range(2):
            self.expect(hw.flash(chip, PLACE, LENGTH + 1) == pattern(LENGTH, 1 + chip) + b'\xff', f'chip {chip} holds other data')
            self.expect(hw.flash(chip, OTHERS, 64) == pattern(64, 40 + chip), f'chip {chip}: the data of the other thread differ')
        expired, feeds = hw.lib.drv_hw_wdt_expired(hw.wdt), hw.lib.drv_hw_wdt_feeds(hw.wdt)
        self.expect(expired == 0 and feeds >= 6, f'watchdog: {expired} resets, {feeds} feeds')
        m.set_var('stage', AWAKE)
        while not self.turn():
            pass
        self.expect(hw.text().endswith(b'end\n'), 'no output after kw_pm_resume()')
        self.expect(hw.gates() == OPEN | OWN, f'gates {hw.gates():#x} at the end')
        # Two copies of 16 words, and what the flash drivers have moved: all of it if the firmware has channels for them.
        # 16워드씩 두 번 복사한 양과 플래시 드라이버가 옮긴 양이다. 펌웨어에 해당 채널들이 있으면 전부 센다.
        by_dma, units = 'drv_dma' in os.path.basename(self.image.path), hw.dma_units()
        self.expect(units >= 32 + 2 * 3 * 256 if by_dma else units == 32, f'{units} units by DMA, expected {"at least 1568" if by_dma else 32}')
        return f'{m.var("passes")} passes of the other thread, {units} units by DMA'

    # ---- samples/two_users/main.c -------------------------------------------------------------------------------------------
    # ---- samples/two_users/main.c 예제
    def sample(self):
        m, hw = self.m, self.hw
        self.until(lambda: m.var('two_users_written') >= 1, 'the first record')
        if self.a.fault == 'removed':
            hw.lib.drv_hw_nor_remove(hw.nor[0])
        self.until(lambda: m.var('two_users_written') >= self.a.records or m.var('two_users_error'), 'the records', turns=400_000)
        self.expect(m.var('two_users_error') == 0, f'the sample has ended with error {m.var("two_users_error") - (1 << 32)}')
        lines = hw.text().decode('latin-1').replace('\r', '').split('\n')
        good = re.compile(r'kw-rtos two_users|recorder: sector [01]|reporter: record (\d+), (\d+)')
        odd = [x for x in lines[:-1] if not good.fullmatch(x)]
        self.expect(not odd, f'lines that no thread has written so: {odd[:3]}')
        numbers = [(int(r[1]), int(r[2])) for r in map(good.fullmatch, lines[:-1]) if r and r[1]]
        self.expect(len(numbers) > 2 and numbers == sorted(set(numbers)) and all(a == b for a, b in numbers),
                    f'the reported records: {numbers[:10]}')
        # The newest record is whole on the chip.
        # 최신 레코드 전체가 칩에 온전히 기록돼 있다.
        number = m.var('two_users_written') - 1
        have = hw.flash(0, DATA + number * 32 % 8192, 4)
        self.expect(int.from_bytes(have, 'little') == number, f'record {number} on the chip: {have.hex()}')
        return f'{number + 1} records, {len(numbers)} reports'

    def go(self):
        self.what = self.sample() if self.m.fw.symbol('two_users_written') else self.app()
        depths = {name: self.follower.deepest.get(16 + line, 0) for name, line in self.hw.irq.items()}
        if self.m.fw.symbol('used_flash'):
            stack = [self.m.var(f'used_{n}') for n in ('start', 'before', 'flash')]
            self.expect(max(stack) <= self.a.stack, f'the calls took {max(stack)} bytes of the stack of a thread, limit {self.a.stack}')
            self.what += f', stack of a thread for kw_dev_init(1), the other calls, class flash: {stack}'
            for name in ('UART0', 'TIM0', 'DMA0'):
                self.expect(depths[name], f'the handler of {name} has not run')
        for name, used in depths.items():
            self.expect(used <= self.a.handler, f'handler of {name}: {used} bytes of stack, limit {self.a.handler}')
        if self.follower.odd:
            self.problems.append(f'entered with a stack pointer that is no multiple of 8: {sorted(self.follower.odd)}')
        self.problems += self.hw.sim.violations[:5]
        return f'{self.what}; handlers: ' + ', '.join(f'{n} {used}' for n, used in depths.items() if used) + f'; {self.m.steps} steps'


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('stub')
    p.add_argument('firmware')
    p.add_argument('--out', default='.')
    p.add_argument('--schedule', choices=('lockstep', 'cycles', 'random'), default='cycles')
    p.add_argument('--cc', default='arm-none-eabi-gcc', help='the compiler of the firmware: the limits measured with GCC 13.3 hold for that one')
    p.add_argument('--handler', type=int)
    p.add_argument('--stack', type=int)
    p.add_argument('--records', type=int, default=12)
    p.add_argument('--fault', choices=('deaf', 'removed'))
    a = p.parse_args()
    # Use the same limits for the normal build and for the images relinked by planted_drv.py.
    # 일반 빌드와 planted_drv.py가 다시 링크한 이미지에 같은 한도를 적용한다.
    # Measured 2026-12-27, two-core Cortex-M0, GCC 10.3, 11.3, 12.3, 13.3, 14.3, 15.3: 552, 604, 548, 580, 572, 564 bytes;
    # Cortex-M3: 520 to 536. The limit was 592, set from 13.3 alone: the 604 of 11.3 is how that compiler lays out the frames.
    # 2026-12-27에 코어 2개인 Cortex-M0에서 측정했다. GCC 10.3, 11.3, 12.3, 13.3, 14.3, 15.3 순서로 552, 604, 548, 580, 572,
    # 564바이트다. Cortex-M3에서는 520~536바이트였다. 기존 한도 592는 13.3만 기준으로 정했다. 11.3의 604는 해당 컴파일러의 프레임
    # 배치 방식에서 나온다.
    dma = os.path.basename(a.firmware) == 'drv_dma.elf'
    if a.stack is None:
        a.stack = 608 if dma else 560
    if a.handler is None:
        a.handler = 200 if dma else ratchet.pick(176, 184, a.cc)
    image, lib = Image(a.firmware), library(a.out)
    if lib is None:
        print('no C compiler of the host')
        return 77
    try:
        r = Run(a, image, lib)
        text = r.go()
    except EmuError as e:
        return verdict(False, f'{image.name}: {str(e)[:1500]}')
    finally:
        os.remove(lib)
    return verdict(True, f'{image.name}: {image.cores} cores: {text}', r.problems)


if __name__ == '__main__':
    sys.exit(main())

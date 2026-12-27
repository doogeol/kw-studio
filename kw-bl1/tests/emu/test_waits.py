"""S6: how long every bounded wait of BL1 really lasts, in cycles of a Cortex-M0 at the clock of the chip.

usage: test_waits.py BUILD_DIR CONFIG BOARD

A bound is a number of polls derived from kw,poll-cycles of the devicetree, the delay a number of loop turns derived from
kw,loop-cycles.  If one of these counts is too high for the code the compiler made, a wait ends too early and BL1 gives up a
device that only needed more time.  So each function that waits is called against a device that never does what the function
waits for, and has to take at least the nominal time.  The delay may take twice its nominal time at most.

Seconds of a poll loop are millions of equal turns.  Once two turns in a row change nothing but one register, by the
same amount in the same number of cycles, the turns up to the last few are added up instead of simulated; the end of the
loop is simulated again.  One case runs both ways and has to give the same time.

If the build has a watchdog, each of these waits also has to serve it all the time (tests/tools/test_variants.py makes such
builds; no board of the project has one).  A write to any register of the watchdog counts as service.
"""
import os
import sys
import unittest

from stub import FILL, Build, DwMshc, EmmcCard, Machine, Sdhci, skip_turns

BUILD, BOARD = Build(*sys.argv[1:3]), sys.argv[3]
E, S, U, C = BUILD.emmc_base, BUILD.spi_base, BUILD.uart_base, BUILD.clk_base
# the device objects, first argument of every function of a driver; 0 where the board has no such device
# 모든 드라이버 함수의 첫 번째 인수인 장치 객체다. 보드에 해당 장치가 없으면 0이다.
EMMC0, SPI0, NOR0, UART0, CLKC = (BUILD.symbols.get('kw_dev_' + label, 0) for label in ('emmc0', 'spi0', 'nor0', 'uart0', 'clkc'))
CMD17_SDHCI = (17 << 8 | 0x3A) << 16 | 0x10
CMD6_SDHCI = (6 << 8 | 0x1B) << 16


def watchdog_base():
    """Address of the watchdog wdt0, 0 without one: the first number of its configuration."""
    def word(addr):
        return int.from_bytes(BUILD.bin[addr - BUILD.bl1_base:][:4], 'little')
    return word(word(BUILD.symbols['kw_dev_wdt0'] + 4)) if 'kw_dev_wdt0' in BUILD.symbols else 0


WATCHDOG, SERVICE_MS = watchdog_base(), 3               # one service per millisecond, and the delay may take twice its time
                                                        # 밀리초마다 한 번씩 서비스하며 지연은 지정한 시간의 두 배까지 걸릴 수
                                                        # 있다.


class SilentCard(EmmcCard):
    """Answers CMD1 for ever with "still busy"."""

    def command(self, index, arg):
        return 0x40FF8080 if index == 1 else None


# what is waited for, function, arguments, milliseconds, registers that do not read as 0 (address -> value)
# 대기 대상, 함수, 인수, 밀리초, 0으로 읽히지 않는 레지스터(주소별 값)
COMMON = [('delay', 'kw_delay_ms', (10,), 10, {})]
SPI = [('SPI byte', 'xspi_xfer', (SPI0, 0), 10, {}),
       ('NOR reset', 'spi_nor_init', (NOR0,), 500, {S + 12: 2, S + 8: 1}),
       ('NOR program', 'spi_nor_program', (NOR0, 0x20220, BUILD.data_base, 4), 20, {S + 12: 2, S + 8: 1})]
UART = [('UART byte', 'xuart_getc', (UART0, 10), 10, {}),
        ('room in the UART', 'xuart_putc', (UART0, 0), 10, {}),
        ('last byte of the UART', 'xuart_flush', (UART0,), 10, {})]
PLL = [('PLL lock', 'clkc_init', (CLKC,), 1, {})]
DW = [('controller reset', 'dw_mshc_init', (EMMC0,), 100, {E: 7}),
      ('clock update', 'dw_mshc_set_clock', (EMMC0, 1), 100, {E + 0x2C: 1 << 31}),
      ('command accepted', 'dw_mshc_cmd', (EMMC0, 13, 0, 0), 100, {E + 0x2C: 1 << 31}),
      ('command done', 'dw_mshc_cmd', (EMMC0, 13, 0, 0), 1000, {}),
      ('device busy', 'dw_mshc_cmd', (EMMC0, 6, 0, 0), 3000, {E + 0x44: 4, E + 0x48: 0x200}),
      ('read data', 'dw_mshc_read512', (EMMC0, BUILD.code_base), 1000, {}),
      ('read over', 'dw_mshc_read512', (EMMC0, BUILD.code_base), 1000, {E + 0x48: 128 << 17}),
      ('room for write data', 'dw_mshc_write512', (EMMC0, BUILD.code_base), 1000, {E + 0x48: 8}),
      ('write over', 'dw_mshc_write512', (EMMC0, BUILD.code_base), 1000, {}),
      ('programming', 'dw_mshc_write512', (EMMC0, BUILD.code_base), 3000, {E + 0x44: 8, E + 0x48: 0x200})]
SDHCI = [('controller reset', 'dwcmshc_init', (EMMC0,), 100, {E + 0x2F: 1}),
         ('clock stable', 'dwcmshc_set_clock', (EMMC0, 1), 100, {}),
         ('command accepted', 'dwcmshc_cmd', (EMMC0, CMD17_SDHCI, 0, 0), 1000, {E + 0x24: 1}),
         ('command done', 'dwcmshc_cmd', (EMMC0, CMD17_SDHCI, 0, 0), 1000, {}),
         ('device busy', 'dwcmshc_cmd', (EMMC0, CMD6_SDHCI, 0, 0), 3000, {E + 0x30: 1}),
         ('read data', 'dwcmshc_read512', (EMMC0, BUILD.code_base), 1000, {}),
         ('read over', 'dwcmshc_read512', (EMMC0, BUILD.code_base), 1000, {E + 0x30: 0x20}),
         ('room for write data', 'dwcmshc_write512', (EMMC0, BUILD.code_base), 1000, {}),
         ('programming', 'dwcmshc_write512', (EMMC0, BUILD.code_base), 3000, {E + 0x30: 0x10})]


def machine(read):
    m = Machine()
    m.map_ram(BUILD.code_base, BUILD.code_size, FILL)
    m.map_ram(BUILD.data_base, BUILD.data_size)
    m.symbols = BUILD.symbols
    m.served, m.longest = 0, 0                          # cycles at the last service, longest time between two
                                                        # 마지막 서비스 시점의 사이클 수와 두 서비스 사이의 최대 시간

    def serve(*_):
        m.longest, m.served = max(m.longest, m.cycles - m.served), m.cycles
    if WATCHDOG:
        m.map_mmio(WATCHDOG, 0x1000, lambda a, s: 0, serve)
    if read:
        for base in sorted({E, S, U, C} - {0}):             # 0: the chip has no such device
                                                            # 0이면 칩에 해당 장치가 없다.
            m.map_mmio(base, 0x1000, read, lambda a, s, v: None)
    m.poke(BUILD.bl1_base, BUILD.bin)
    return m


class Waits(unittest.TestCase):
    def measure(self, m, function, args, skip=True):
        """Milliseconds from the call of a function to its return.  skip only with registers that never change."""
        back = BUILD.code_base                          # nothing is there: only the return gets to this address
                                                        # 이곳에는 아무것도 없다. 반환해야만 이 주소에 도달한다.
        m.start(BUILD.stack_top, BUILD.symbols[function] | 1)
        m.regs[:len(args)] = args
        m.regs[14] = back | 1
        begin = m.served = m.cycles
        while m.run(5000 if skip else 1 << 40, until=back) != 'until':
            before = m.served
            skip_turns(m, BUILD)
            if m.served != before:                      # the turns that were added up served it too
                                                        # 합산한 루프 반복 중에도 서비스했다.
                m.served = m.cycles
            if m.regs[15] == back:
                break
        if WATCHDOG:
            silent = max(m.longest, m.cycles - m.served) * 1000 / BUILD.clock_hz
            self.assertLess(silent, SERVICE_MS, '%s leaves the watchdog alone for %.2f ms' % (function, silent))
        return (m.cycles - begin) * 1000 / BUILD.clock_hz

    def test_skipping_turns_gives_the_same_time(self):
        for host, function, args, registers in (('dw', 'dw_mshc_cmd', (EMMC0, 13, 0, 0), {E + 0x2C: 1 << 31}),
                                                ('sdhci', 'dwcmshc_set_clock', (EMMC0, 1), {})):
            if BUILD.emmc and BUILD.host == host:
                times = [self.measure(machine(lambda a, s: registers.get(a, 0)), function, args, skip) for skip in (True, False)]
                self.assertEqual(*times)

    def test_waits(self):
        cases = COMMON + (SPI if BUILD.nor else []) + (UART if BUILD.stream else []) + (PLL if BUILD.pll_hz else [])
        self.assertEqual('clkc_init' in BUILD.symbols, bool(BUILD.pll_hz), 'the clock set-up is in a build with a PLL')
        if BUILD.emmc:
            cases = cases + (DW if BUILD.host == 'dw' else SDHCI)
        ratios = {}
        for name, function, args, ms, registers in cases:
            with self.subTest(name):
                took = self.measure(machine(lambda a, s: registers.get(a, 0)), function, args)
                self.assertGreaterEqual(took, ms, '%s gives up after %.2f ms' % (function, took))
                if name == 'delay':
                    self.assertLessEqual(took, 2 * ms)
                ratios[name] = took / ms
        if BUILD.emmc:                              # CMD1 for about a second, on the model of the host
                                                    # 호스트 모델에서 약 1초 동안 CMD1을 보낸다.
            m = machine(None)
            if BUILD.host == 'dw':
                DwMshc(m, E, SilentCard(), BUILD.clock_hz, BUILD.emmc_fifo)
            else:
                Sdhci(m, E, SilentCard(), BUILD.clock_hz)
            ratios['CMD1 loop'] = self.measure(m, 'kw_mmc_init', (EMMC0,), skip=False) / 1000
            self.assertGreaterEqual(ratios['CMD1 loop'], 1)
            self.assertEqual(m.regs[0], 0xFFFFFFFF)
        with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'check-inventory.tsv')) as f:
            known = [line.split('\t')[2] for line in f if line.startswith('wait\t%s\t' % BOARD)]
        self.assertEqual([name for name in known if name not in ratios], [], 'waits that are not measured any more')
        type(self).line = 'S6  measured / nominal time: ' + ', '.join('%s %.3f' % r for r in ratios.items())


if __name__ == '__main__':
    del sys.argv[1:]
    program = unittest.main(exit=False)
    print(getattr(Waits, 'line', 'S6  not measured'))
    sys.exit(not program.result.wasSuccessful())

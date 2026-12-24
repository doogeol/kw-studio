"""S6: how long every bounded wait of BL1 really lasts, in cycles of a Cortex-M0 at the clock of the chip.

usage: test_waits.py BUILD_DIR CONFIG dw|sdhci

A bound is a number of polls derived from KW_CHIP_POLL_CYCLES, the delay a number of loop turns derived from
KW_CHIP_LOOP_CYCLES.  If one of these counts is too high for the code the compiler made, a wait ends too early and BL1 gives
up a device that only needed more time.  So each function that waits is called against a device that never does what the
function waits for, and has to take at least the nominal time.  The delay may take twice its nominal time at most.

Seconds of a poll loop are millions of equal turns.  Once two turns in a row change nothing but one register, by the
same amount in the same number of cycles, the turns up to the last few are added up instead of simulated; the end of the
loop is simulated again.  One case runs both ways and has to give the same time.
"""
import sys
import unittest

from stub import FILL, Build, DwMshc, EmmcCard, Machine, Sdhci, skip_turns

BUILD = Build(*sys.argv[1:4])
E, S, U, C = BUILD.emmc_base, BUILD.spi_base, BUILD.uart_base, BUILD.clk_base
CMD17_SDHCI = (17 << 8 | 0x3A) << 16 | 0x10
CMD6_SDHCI = (6 << 8 | 0x1B) << 16


class SilentCard(EmmcCard):
    """Answers CMD1 for ever with "still busy"."""

    def command(self, index, arg):
        return 0x40FF8080 if index == 1 else None


# what is waited for, function, arguments, milliseconds, registers that do not read as 0 (address -> value)
COMMON = [('delay', 'bl1_delay_ms', (10,), 10, {})]
SPI = [('SPI byte', 'spi_xfer', (0,), 10, {}),
       ('NOR reset', 'nor_init', (), 500, {S + 8: 1, S + 4: 1}),
       ('NOR program', 'nor_program', (0x20220, BUILD.data_base, 4), 20, {S + 8: 1, S + 4: 1})]
UART = [('UART byte', 'uart_getc', (10,), 10, {}),
        ('room in the UART', 'uart_putc', (0,), 10, {})]
PLL = [('PLL lock', name, (), 1, {}) for name in BUILD.symbols if name.endswith('_clock_init')]     # the function of the chip
DW = [('controller reset', 'host_init', (), 100, {E: 7}),
      ('clock update', 'host_clock', (1,), 100, {E + 0x2C: 1 << 31}),
      ('command accepted', 'host_cmd', (13, 0, 0), 100, {E + 0x2C: 1 << 31}),
      ('command done', 'host_cmd', (13, 0, 0), 1000, {}),
      ('device busy', 'host_cmd', (6, 0, 0), 3000, {E + 0x44: 4, E + 0x48: 0x200}),
      ('read data', 'host_read512', (BUILD.code_base,), 1000, {}),
      ('read over', 'host_read512', (BUILD.code_base,), 1000, {E + 0x48: 128 << 17}),
      ('room for write data', 'host_write512', (BUILD.code_base,), 1000, {E + 0x48: 8}),
      ('write over', 'host_write512', (BUILD.code_base,), 1000, {}),
      ('programming', 'host_write512', (BUILD.code_base,), 3000, {E + 0x44: 8, E + 0x48: 0x200})]
SDHCI = [('controller reset', 'host_init', (), 100, {E + 0x2F: 1}),
         ('clock stable', 'host_clock', (1,), 100, {}),
         ('command accepted', 'host_cmd', (CMD17_SDHCI, 0, 0), 1000, {E + 0x24: 1}),
         ('command done', 'host_cmd', (CMD17_SDHCI, 0, 0), 1000, {}),
         ('device busy', 'host_cmd', (CMD6_SDHCI, 0, 0), 3000, {E + 0x30: 1}),
         ('read data', 'host_read512', (BUILD.code_base,), 1000, {}),
         ('read over', 'host_read512', (BUILD.code_base,), 1000, {E + 0x30: 0x20}),
         ('room for write data', 'host_write512', (BUILD.code_base,), 1000, {}),
         ('programming', 'host_write512', (BUILD.code_base,), 3000, {E + 0x30: 0x10})]


def machine(read):
    m = Machine()
    m.map_ram(BUILD.code_base, BUILD.code_size, FILL)
    m.map_ram(BUILD.data_base, BUILD.data_size)
    m.symbols = BUILD.symbols
    if read:
        for base in (E, S, U, C):
            m.map_mmio(base, 0x1000, read, lambda a, s, v: None)
    m.poke(BUILD.bl1_base, BUILD.bin)
    return m


class Waits(unittest.TestCase):
    def measure(self, m, function, args, skip=True):
        """Milliseconds from the call of a function to its return.  skip only with registers that never change."""
        back = BUILD.code_base                          # nothing is there: only the return gets to this address
        m.start(BUILD.stack_top, BUILD.symbols[function] | 1)
        m.regs[:len(args)] = args
        m.regs[14] = back | 1
        begin = m.cycles
        while m.run(5000 if skip else 1 << 40, until=back) != 'until':
            skip_turns(m, BUILD)
            if m.regs[15] == back:
                break
        return (m.cycles - begin) * 1000 / BUILD.clock_hz

    def test_skipping_turns_gives_the_same_time(self):
        for host, function, args, registers in (('dw', 'host_cmd', (13, 0, 0), {E + 0x2C: 1 << 31}),
                                                ('sdhci', 'host_clock', (1,), {})):
            if BUILD.emmc and BUILD.host == host:
                times = [self.measure(machine(lambda a, s: registers.get(a, 0)), function, args, skip) for skip in (True, False)]
                self.assertEqual(*times)

    def test_waits(self):
        cases = COMMON + (SPI if BUILD.nor else []) + (UART if BUILD.stream else []) + (PLL if BUILD.pll_hz else [])
        self.assertEqual(len(PLL), bool(BUILD.pll_hz), 'the clock set-up of a chip with a PLL ends in _clock_init')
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
            m = machine(None)
            if BUILD.host == 'dw':
                DwMshc(m, E, SilentCard(), BUILD.clock_hz, BUILD.emmc_fifo)
            else:
                Sdhci(m, E, SilentCard(), BUILD.clock_hz)
            ratios['CMD1 loop'] = self.measure(m, 'emmc_init', (), skip=False) / 1000
            self.assertGreaterEqual(ratios['CMD1 loop'], 1)
            self.assertEqual(m.regs[0], 0xFFFFFFFF)
        type(self).line = 'S6  measured / nominal time: ' + ', '.join('%s %.3f' % r for r in ratios.items())


if __name__ == '__main__':
    del sys.argv[1:4]
    program = unittest.main(exit=False)
    print(getattr(Waits, 'line', 'S6  not measured'))
    sys.exit(not program.result.wasSuccessful())

#!/usr/bin/env python3
"""A valid call and its wrong-class counterparts must differ at compile time."""
import argparse
from pathlib import Path
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[2]
TYPES = ('mmc', 'flash', 'spi', 'serial', 'watchdog')
CALLS = {
    'mmc': ('kw_mmc_init(d)', 'kw_mmc_read(d, 0, 0, 0, p)', 'kw_mmc_done(d)',
            'kw_mmc_host_init(d)', 'kw_mmc_host_clock(d, 1)', 'kw_mmc_host_read512(d, p)',
            'kw_mmc_host_cmd(d, KW_MMC_CMD0, 0, 0)'),
    'flash': ('kw_flash_init(d)', 'kw_flash_read(d, 0, 0, p)'),
    'spi': ('kw_spi_init(d)', 'kw_spi_cs(d, 0)', 'kw_spi_xfer(d, 0x05)'),
    'serial': ('kw_uart_init(d)', 'kw_uart_putc(d, 0)', 'kw_uart_getc(d, 0)', 'kw_uart_flush(d)'),
    'watchdog': ('kw_watchdog_unwrap(d)',),
}


class Handles(unittest.TestCase):
    def compile(self, text, good=True):
        cmd = [ARGS.cc, '-std=c11', '-fsyntax-only', '-I', str(ROOT / 'include'), '-I', ARGS.gen, '-x', 'c', '-']
        result = subprocess.run(cmd, input='#include <kw/typed.h>\n' + text, text=True, capture_output=True, timeout=30)
        if good:
            self.assertEqual(result.returncode, 0, result.stderr)
        else:
            self.assertGreater(result.returncode, 0, text)

    def test_roles(self):
        self.compile('''void check(uint8_t *buf) {
    kw_flash_t f = KW_HANDLE(BOOT_FLASH);
    kw_mmc_t m = KW_HANDLE(BOOT_MMC);
    kw_serial_t u = KW_HANDLE(RECOVERY_UART);
    kw_watchdog_t w = KW_HANDLE(WATCHDOG);
    kw_flash_read(f, 0, 0, buf);
    kw_flash_read(KW_DEV_BOOT_FLASH, 0, 0, buf);
    kw_mmc_done(m);
    kw_uart_flush(u);
    (void)kw_watchdog_unwrap(w);
}''')
        self.compile('void check(void) { kw_flash_init(KW_HANDLE(RECOVERY_UART)); }', False)

    def test_driver_table(self):
        # A declaration in the generated C file alone cannot catch a conflicting driver in another file.
        facts = (Path(ARGS.gen) / 'devicetree_facts.h').read_text(encoding='utf-8')
        for name, kind in [('spi_nor', 'flash'), ('xspi', 'spi'), ('xuart', 'uart'), ('dw_mshc', 'mmc'), ('dwcmshc', 'mmc')]:
            if '#define KW_DT_HAS_%s 1' % name.upper() in facts:
                with self.subTest(driver=name):
                    declaration = 'extern const struct kw_%s_ops ' + name + '_api;'
                    self.compile(declaration % kind)
                    self.compile(declaration % ('mmc' if kind == 'flash' else 'flash'), False)

    def test_class_calls(self):
        for expected, calls in CALLS.items():
            for call in calls:
                for kind in TYPES:
                    with self.subTest(operation=call, handle=kind):
                        self.compile('void check(kw_%s_t d, uint8_t *p) { %s; }' % (kind, call), kind == expected)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--cc', required=True)
    parser.add_argument('--gen', required=True)
    ARGS, rest = parser.parse_known_args()
    unittest.main(argv=[__file__] + rest, verbosity=0)

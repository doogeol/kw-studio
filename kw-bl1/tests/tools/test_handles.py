#!/usr/bin/env python3
"""Compile the public operations with every class of handle and check each driver table."""
from pathlib import Path
import argparse
import re
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[2]
OPERATIONS = {
    'mmc': ('kw_mmc_init(d)', 'kw_mmc_read(d,1,128,0,p)', 'kw_mmc_write(d,1,129,p,32)', 'kw_mmc_done(d)',
            'kw_mmc_host_init(d)', 'kw_mmc_host_clock(d,1)', 'kw_mmc_host_cmd(d,0,0,0)',
            'kw_mmc_host_read512(d,p)', 'kw_mmc_host_write512(d,p)'),
    'flash': ('kw_flash_init(d)', 'kw_flash_read(d,256,0,p)', 'kw_flash_program(d,0x20220,p,4)'),
    'spi': ('kw_spi_init(d)', 'kw_spi_cs(d,1)', 'kw_spi_xfer(d,3)'),
    'serial': ('kw_uart_init(d)', 'kw_uart_putc(d,0)', 'kw_uart_getc(d,1)', 'kw_uart_flush(d)'),
    'watchdog': ('kw_watchdog_unwrap(d)',),
    'clock': ('kw_clock_unwrap(d)',),
}


class Handles(unittest.TestCase):
    def compile(self, source, valid):
        args = [ARG.cc, '-std=c11', '-fsyntax-only', '-I', str(ROOT / 'include'), '-I', ARG.gen, '-x', 'c', '-']
        result = subprocess.run(args, input='#include <kw/typed.h>\n' + source, text=True, capture_output=True, timeout=30)
        if valid:
            self.assertEqual(result.returncode, 0, result.stderr)
        else:
            self.assertGreater(result.returncode, 0, source)

    def test_examples(self):
        text = (ROOT / 'doc' / 'drivers.md').read_text(encoding='utf-8')
        source, = re.findall(r'^```c\n(#include <kw/typed.h>.*?)^```$', text, re.M | re.S)
        self.compile(source, True)
        self.compile(source.replace('KW_HANDLE(BOOT_FLASH)', 'KW_HANDLE(RECOVERY_UART)'), False)

    def test_roles(self):
        self.compile('''void use(const struct kw_device *p, uint8_t *buf) {
    kw_flash_t f = kw_flash_bind(KW_HANDLE(BOOT_FLASH), p);
    kw_flash_read(f, 256, 0, buf);
    kw_flash_read(KW_DEV_BOOT_FLASH, 256, 0, buf);
    kw_mmc_done(KW_HANDLE(BOOT_MMC));
    kw_uart_flush(KW_HANDLE(RECOVERY_UART));
    (void)kw_clock_unwrap(KW_HANDLE(CLOCK));
    (void)kw_watchdog_unwrap(KW_HANDLE(WATCHDOG));
}''', True)
        self.compile('void test(void) { kw_flash_init(KW_HANDLE(RECOVERY_UART)); }', False)
        self.compile('kw_mmc_t test(void) { return KW_HANDLE(BOOT_FLASH); }', False)

    def test_calls(self):
        for expected, expressions in OPERATIONS.items():
            for call in expressions:
                for kind in OPERATIONS:
                    with self.subTest(call=call, handle=kind):
                        self.compile('void use(kw_%s_t d, uint8_t *p) { %s; }' % (kind, call), kind == expected)

    def test_tables(self):
        facts = (Path(ARG.gen) / 'devicetree_facts.h').read_text(encoding='utf-8')
        for driver, table in (('dw_mshc', 'mmc'), ('dwcmshc', 'mmc'), ('spi_nor', 'flash'), ('xspi', 'spi'),
                              ('xuart', 'uart'), ('clkc', 'clock')):
            if '#define KW_DT_HAS_%s 1' % driver.upper() in facts:
                declaration = 'extern const struct kw_%s_ops ' + driver + '_api;'
                with self.subTest(driver=driver):
                    self.compile(declaration % table, True)
                    self.compile(declaration % ('spi' if table == 'flash' else 'flash'), False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--cc', required=True)
    parser.add_argument('--gen', required=True)
    ARG, rest = parser.parse_known_args()
    unittest.main(argv=[__file__] + rest, verbosity=0)

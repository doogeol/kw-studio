#!/usr/bin/env python3
"""The serial class and the console as compiled code: headers alone, with and without a console and the driver model, the
size of a port, what a firmware without a console or without the model keeps."""
import os
import subprocess
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_driver_headers import KINDS, ROOT, Compile

CONSOLE = '''#include <kw/device.h>
#include <kw/class.h>
#define KW_DT_NUM_DEVICES 1
extern const struct kw_device *const kw_devices[1];
extern const uint8_t kw_dev_class[1];
extern const struct kw_device kw_dev_uart0;
#define KW_DT_CONSOLE (&kw_dev_uart0)
'''
SIZES = '''#include <kw/drivers/serial.h>
_Static_assert(sizeof(struct kw_serial_port) == 32 + (KW_CFG_SERIAL_RX_RING > 0 ? 48 + KW_CFG_SERIAL_RX_RING : 0) +
               (KW_CFG_SERIAL_TX_RING > 0 ? 80 + KW_CFG_SERIAL_TX_RING : 0), "the sizes that kw/drivers/serial.h states");
_Static_assert(sizeof(struct kw_uart_config) == 8 && sizeof(struct kw_uart_stats) == 8, "");
'''
THUMB = ('cortex-m0', 'cortex-m3', 'cortex-m4f', 'cortex-m7f')


class SerialClass(Compile):
    def setUp(self):
        super().setUp()
        self.expect(self.run_tool('kwdtgen.py', 'bindings', '-b', os.path.join(ROOT, 'dts', 'bindings'), '-o', self.path('gen')), 0)
        for name, text in (('with', CONSOLE), ('without', '#include <stdint.h>\n')):
            os.mkdir(self.path(name))
            self.write(f'{name}/devicetree_generated.h', text)
        drivers = f'-I{os.path.join(ROOT, "drivers")}'
        self.console = (f'-I{self.path("with")}', f'-I{self.path("gen")}', drivers)
        self.silent = (f'-I{self.path("without")}', f'-I{self.path("gen")}', drivers)

    def symbols(self, obj):
        return set(subprocess.run(['arm-none-eabi-nm', '-u', obj], capture_output=True, text=True, check=True).stdout.split()) - {'U'}

    def test_headers(self):
        for kind in KINDS:
            with self.subTest(kind=kind):
                for text in ('#include <kw/console.h>\n', '#include <kw/console.h>\n#include <kw/kw.h>\n',
                             '#include <kw/kw.h>\n#include <kw/console.h>\n'):
                    for flags in (self.console, self.silent, (*self.console, '-DKW_CFG_DRIVER_MODEL=0'),
                                  (*self.silent, '-DKW_CFG_DRIVER_MODEL=0')):
                        self.accepted(kind, text, *flags)
                for flags in ((), ('-DKW_CFG_DRIVER_MODEL=0',), ('-DKW_CFG_SHELL=0',)):
                    self.accepted(kind, '#include <kw/serial_shell.h>\n\n', *self.silent, *flags)

    def test_a_call_is_never_compiled_away_with_a_console(self):
        """kw/console.h as the first and as the last header: no order of the headers makes the calls empty."""
        use = 'void f(void);\nvoid f(void) { kw_console_puts("x"); }\n'
        for text in ('#include <kw/console.h>\n#include <kw/kw.h>\n', '#include <kw/kw.h>\n#include <kw/console.h>\n'):
            self.assertIn('kw_console_puts', self.symbols(self.accepted('cortex-m3', text + use, *self.console)))
            self.assertEqual(self.symbols(self.accepted('cortex-m3', text + use, *self.silent)), set())
            self.assertEqual(self.symbols(self.accepted('cortex-m3', text + use, *self.console, '-DKW_CFG_DRIVER_MODEL=0')), set())

    def test_sizes_of_a_port(self):
        for kind in THUMB:
            for rx, tx in ((0, 0), (64, 0), (0, 16), (64, 64)):
                self.accepted(kind, SIZES, f'-DKW_CFG_SERIAL_RX_RING={rx}', f'-DKW_CFG_SERIAL_TX_RING={tx}')

    def test_sources(self):
        """Every CPU kind, ring and number of cores; no console: console.c is empty. A module sees prototypes only."""
        for kind in KINDS:
            with self.subTest(kind=kind):
                for rx, tx, n in ((0, 0, 1), (64, 0, 1), (0, 16, 1), (64, 16, 2)):
                    cores = (f'-DKW_CFG_NUM_CORES={n}', *(('-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK',) if n > 1 else ()))
                    for name in ('serial_core', 'console', 'serial_shell', 'xuart'):
                        self.accepted(kind, f'drivers/serial/{name}.c', *self.console, *cores, '-DKW_CFG_MODULES=1',
                                      '-DKW_CFG_DRIVER_MODULES=1', f'-DKW_CFG_SERIAL_RX_RING={rx}', f'-DKW_CFG_SERIAL_TX_RING={tx}')
                self.accepted(kind, '#include <kw/drivers/serial.h>\nint f(const struct kw_device *d);\n'
                                    'int f(const struct kw_device *d) { return kw_serial_write(d, "x", 1); }\n', '-DKW_MODULE_BUILD')
        self.assertEqual(self.sizes(self.accepted('cortex-m0', 'drivers/serial/console.c', *self.silent)), {})
        self.rejected('cortex-m3', '#include <kw/drivers/serial.h>\nvoid f(const struct kw_device *d);\n'
                                   'void f(const struct kw_device *d) { kw_uart_tx_irq(d, 1); }\n', 'kw_uart_tx_irq', '-DKW_MODULE_BUILD')

    def test_the_fast_path(self):
        """One jump into the driver in kw_serial_write(), and no call of the port lock that is not needed."""
        f = self.functions(self.accepted('cortex-m3', 'drivers/serial/serial_core.c', *self.console))
        for name in ('kw_serial_write', 'kw_serial_write_polled', 'kw_serial_read', 'kw_serial_rx_service'):
            jumps = [i for i in f[name] if i.startswith('blx') or i.startswith('bx r')]
            self.assertLessEqual(len(jumps), 2 if name == 'kw_serial_rx_service' else 1, f'{name}: {jumps}')


if __name__ == '__main__':
    unittest.main()

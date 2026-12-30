#!/usr/bin/env python3
"""Type errors must be errors even without -Werror. Always compile a valid call first."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'devicetree'))
import dt_run


# Each class has one call whose first argument must accept only that handle type or a device pointer.
# 각 클래스에서 첫 인자로 해당 핸들이나 장치 포인터만 받는 호출 하나를 검사한다.
CLASS_CALLS = (
    ('clock', 'kw_clkdev_get_rate({}, 0)'),
    ('hwtimer', 'kw_hwtimer_read({})'),
    ('serial', 'kw_serial_write({}, buf, sizeof buf)'),
    ('i2c', 'kw_i2c_recover({})'),
    ('spi', 'kw_spi_lock({})'),
    ('spmi', 'kw_spmi_read({}, 0, 0, (uint8_t *)buf, 1)'),
    ('dma', 'kw_dma_poll({})'),
    ('mmc', 'kw_emmc_sync({})'),
    ('flash', 'kw_flash_read({}, 0, buf, 1)'),
    ('block', 'kw_block_sync({})'),
    ('watchdog', 'kw_wdt_feed({})'),
    ('hwlock', 'kw_hwlock_bind({}, NULL).slot'),
)


class DeviceTypes(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        scratch = tempfile.TemporaryDirectory(prefix='kw-types-')
        cls.addClassCleanup(scratch.cleanup)
        root, out = dt_run.ROOT, scratch.name
        dt_run.generate(out, [os.path.join(root, 'boards/ref_m3/board.dts')],
                        dt_run.search_path(['kwref_arm_m3', 'kwref_arm'], ['ref_m3']))
        paths = [out, dt_run.headers(os.path.join(out, 'common'))]
        paths += [os.path.join(root, d) for d in ('include', 'arch/sim/include', 'soc/sim', 'drivers')]
        cls.cc = [dt_run.compiler(), '-std=c11', '-fsyntax-only', '-DKW_CFG_NUM_CORES=1',
                  *('-I' + d for d in paths), '-include', 'devicetree_facts.h']

    def compile_call(self, expr, *, module=False, valid=True, config=()):
        code = '#include <kw/typed.h>\nint test(void) {char buf[8]; (void)buf; return ' + expr + ';}\n'
        args = ['-DKW_MODULE_BUILD=1'] if module else []
        if not valid:
            args.append('-w')
        args.extend('-DKW_CFG_' + name + '=1' for name in config)
        proc = subprocess.run([*self.cc, *args, '-x', 'c', '-'], input=code, text=True,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
        self.assertEqual(proc.returncode == 0, valid, expr + '\n' + proc.stdout)

    def test_without_drivers(self):
        code = ('#include <kw/typed.h>\n'
                '#if defined(KW_HANDLE) || defined(kw_flash_read)\n'
                '#error device model is disabled\n#endif\n')
        subprocess.run([*self.cc, '-DKW_CFG_DRIVER_MODEL=0', '-Werror', '-x', 'c', '-'],
                       input=code, text=True, check=True)

    def test_one_byte(self):
        for module in (False, True):
            self.compile_call('sizeof(char[sizeof(kw_flash_t) == 1 && sizeof(kw_serial_t) == 1 ? 1 : -1])', module=module)

    def test_all_classes(self):
        """Every class has a distinct byte type and works with common device operations."""
        kinds = [kind for kind, _ in CLASS_CALLS]
        types = ', '.join(f'kw_{k}_t: {i}' for i, k in enumerate(kinds))
        lines = ['#include <kw/typed.h>', 'int test(const char *alias) {', 'int status = 0;']
        for i, k in enumerate(kinds):
            lines += [f'kw_{k}_t h{i} = kw_{k}_find(alias);',
                      f'_Static_assert(sizeof h{i} == 1 && _Generic(h{i}, {types}) == {i}, "handle {k}");',
                      f'status += kw_dev_get(h{i});',
                      f'(void)kw_dev_state(h{i}); kw_dev_put(h{i});',
                      f'(void)kw_{k}_bind(h{i}, kw_{k}_unwrap(h{i}));']
        lines += ['return status;', '}']
        for extra in ([], ['-DKW_MODULE_BUILD=1']):
            subprocess.run([*self.cc, *extra, '-Wall', '-Wextra', '-Werror', '-x', 'c', '-'],
                           input='\n'.join(lines), text=True, check=True)

    def test_example(self):
        doc = Path(dt_run.ROOT) / 'doc'
        example = doc / 'examples/flash_read.c'
        source = example.read_text(encoding='utf-8')
        shared = source[source.index('#include <kw/typed.h>'):source.index('#ifndef KW_MODULE_BUILD')].strip()
        guide = (doc / 'spi-flash.md').read_text(encoding='utf-8')
        self.assertTrue(f'```c\n{shared}\n```' in guide,
                        'Update the shared read16/read_named example in doc/spi-flash.md from doc/examples/flash_read.c')
        init = source[source.index('struct settings_reader {'):source.index('/* If a runtime selection')].strip()
        self.assertIn(f'```c\n{init}\n```', guide)
        for extra in ([], ['-DKW_MODULE_BUILD=1']):
            subprocess.run([*self.cc, *extra, '-Wall', '-Wextra', '-Werror', example], check=True)

    def test_fixed_device(self):
        """A fixed NOR alias needs neither a name lookup nor a call to the slot resolver."""
        code = ('#include <kw/typed.h>\n'
                'const struct kw_device *pick(void) { return kw_flash_unwrap(KW_HANDLE(NOR0)); }\n')
        args = [arg for arg in self.cc if arg != '-fsyntax-only']
        asm = subprocess.run([*args, '-Os', '-S', '-x', 'c', '-', '-o', '-'], input=code, text=True,
                             stdout=subprocess.PIPE, check=True).stdout
        self.assertNotIn('kw_dev_find_slot', asm)
        self.assertNotIn('kw_dev_resolve_slot', asm)
        self.assertIn('kw_dev_nor0', asm)

    @unittest.skipUnless(shutil.which('cc'), 'needs the host compiler')
    def test_large_registry_dispatch(self):
        """Exercise the final address check on both sides of the inline threshold."""
        from test_kwdt_model import BOARD, HEAD, extra_clocks

        root = Path(dt_run.ROOT)
        bindings = (str(root / 'tests/tools/dt_bindings'),)
        source = '''#include "devicetree_generated.c"
#include <kw/drivers/clock.h>
#include <kw/drivers/serial.h>
const struct kw_driver kw_drv_clkc = {0}, kw_drv_xuart = {0};
const struct kw_serial_ops xuart_api = {0};
static int enable(const struct kw_device *dev, uint32_t id) { (void)dev; return (int)id; }
const struct kw_clock_ops clkc_api = { .enable = enable };
int main(void)
{
    struct kw_device copy = kw_dev_clkc;
    for (unsigned i = 0; i < KW_DT_NUM_DEVICES; i++) {
        const struct kw_device *dev = kw_devices[i];
        if (kw_clkdev_enable(dev, 5) != (dev == &kw_dev_uart0 ? KW_EINVAL : 5))
            return 1;
    }
    return kw_clkdev_enable(NULL, 5) != KW_EINVAL || kw_clkdev_enable(&copy, 5) != KW_EINVAL;
}
'''
        with tempfile.TemporaryDirectory(prefix='kw-many-') as folder:
            out = Path(folder)
            common = dt_run.headers(str(out / 'common'), bindings=bindings)
            paths = [out, common, root / 'include', root / 'arch/sim/include', root / 'soc/sim', root / 'drivers']
            for count in (6, 7, 253):
                with self.subTest(count=count):
                    board = out / 'board.dts'
                    board.write_text(HEAD + BOARD % ('', '', extra_clocks(count - 1)), encoding='utf-8')
                    dt_run.generate(str(out), [str(board)], dt_run.search_path([]), bindings=bindings)
                    test = str(out / 'test')
                    subprocess.run(['cc', '-std=c11', '-Os', '-Wall', '-Wextra', '-Werror', '-DKW_CFG_DRIVER_MODEL=1',
                                    '-DKW_CFG_NUM_CORES=1', *('-I' + str(d) for d in paths), '-include', 'devicetree_facts.h',
                                    '-x', 'c', '-', '-o', test], input=source, text=True, check=True)
                    subprocess.run([test], check=True)

    def test_board_alias(self):
        self.compile_call('kw_flash_read(KW_HANDLE(NOR0), 0, buf, sizeof(buf))')
        self.compile_call('kw_flash_read(KW_HANDLE(UART0), 0, buf, sizeof(buf))', valid=False)
        self.compile_call('kw_serial_write(KW_HANDLE(UART0), buf, sizeof(buf))')
        self.compile_call('kw_serial_write(KW_HANDLE(NOR0), buf, sizeof(buf))', valid=False)
        self.compile_call('kw_wdt_feed(KW_HANDLE(WDT0))')
        self.compile_call('kw_wdt_feed(KW_HANDLE(I2C0))', valid=False)
        self.compile_call('kw_emmc_sync(KW_HANDLE(MMC0))')
        self.compile_call('kw_emmc_sync(KW_HANDLE(NOR0))', valid=False)
        self.compile_call('kw_flash_bind(KW_HANDLE(UART0), kw_dev_find("nor0")).slot != 0u', valid=False)

    def test_class_calls(self):
        """Check device arguments in firmware and modules without relying on warning levels."""
        for module in (False, True):
            for kind, call in CLASS_CALLS:
                with self.subTest(module=module, kind=kind):
                    self.compile_call(call.format(f'kw_{kind}_find("dev")'), module=module)
                for other, _ in CLASS_CALLS:
                    if other != kind:
                        with self.subTest(module=module, kind=kind, other=other):
                            self.compile_call(call.format(f'kw_{other}_find("dev")'), module=module, valid=False)

    def test_adapters(self):
        self.compile_call('kw_sup_start(KW_HANDLE(WDT0), 25)', config=('SUPERVISE',))
        self.compile_call('kw_sup_start(NULL, 25)', config=('SUPERVISE',))
        self.compile_call('kw_sup_start(KW_HANDLE(UART0), 25)', config=('SUPERVISE',), valid=False)
        self.compile_call('kw_shell_serial_io(NULL, KW_HANDLE(UART0))', config=('SHELL',))
        self.compile_call('kw_shell_serial_io(NULL, KW_HANDLE(WDT0))', config=('SHELL',), valid=False)
        opts = ('I2C_TARGET', 'I2C_MAP')
        for module in (False, True):
            self.compile_call('kw_i2c_port_bind(NULL, kw_i2c_find("i2c0"), NULL, buf, 8)', module=module, config=opts)
            self.compile_call('kw_i2c_port_bind(NULL, kw_serial_find("uart0"), NULL, buf, 8)',
                              module=module, config=opts, valid=False)

    def test_lookup(self):
        for module in (False, True):
            with self.subTest(module=module):
                self.compile_call('kw_flash_read(kw_flash_find("nor0"), 0, buf, 1)', module=module)
                self.compile_call('kw_flash_read(kw_dev_find("nor0"), 0, buf, 1)', module=module)
                self.compile_call('kw_flash_read(kw_serial_find("uart0"), 0, buf, 1)', module=module, valid=False)
                self.compile_call('kw_block_sync(kw_flash_find("nor0"))', module=module, valid=False)


if __name__ == '__main__':
    if not dt_run.compiler():
        sys.exit(77)
    unittest.main()

#!/usr/bin/env python3
"""Tests of the driver lint (kwdtgen.py lint): one small bad file per rule, and the drivers of the tree."""
import json
import os
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
from kwdt import DtError
from kwdt.binding import load_bindings, load_classes
from kwdt.lint import lint, lint_file

GOOD = """/* volatile in a comment, __asm in "a string" */
#include "kw/drv_os.h"
static int xx_probe(const struct kw_device *dev) { return kw_reg_read32(((const struct xx_cfg *)dev->cfg)->res.base) ? 0 : KW_ENODEV; }
const struct kw_driver kw_drv_xx = {
    .init = kw_drv_init_ok, .open = kw_drv_open_ok, .close = kw_drv_open_ok,
    .read = kw_drv_read_nosup, .write = kw_drv_write_nosup, .ioctl = kw_drv_ioctl_nosup, .probe = xx_probe,
};
"""
LOCKED = '.probe = xx_probe, .suspend = xx_down, .remove = xx_down,'     # what a driver with a lock names
DOWN = 'static int xx_down(const struct kw_device *dev) { kw_drv_mutex_lock(&D(dev)->lock); kw_drv_mutex_unlock(&D(dev)->lock); return 0; }\n'
ISR = 'static int xx_isr(const struct kw_device *dev) { kw_drv_spin_lock(&D(dev)->spin); kw_drv_wake(&D(dev)->wait); return 1; }\n'


def body(text, more):
    """The file with more code after its second line."""
    head = ''.join(text.splitlines(True)[:2])
    return head + more + text[len(head):]


CASES = [   # (rule, line the message must name, text to insert after line 2, or a function of the good file)
    ('reg-only', 3, 'static volatile int flag;\n'),
    ('reg-only', 3, 'static int peek(void) { return *(int *)0x40001000; }\n'),
    ('no-asm', 3, 'static void nop(void) { __asm__("nop"); }\n'),
    ('no-arch', 3, '#include "kw/arch/arm/sysreg.h"\n'),
    ('no-arch', 3, 'static void off(void) { kw_arch_irq_disable(3); }\n'),
    ('no-arch', 3, '#include "kw/drv_arch.h"\n'),
    ('wake-lock', 3, ISR.replace('kw_drv_spin_lock(&D(dev)->spin); ', '')),
    ('lock-callbacks', 5, DOWN),
    ('lock-callbacks', 5, lambda s: body(s, DOWN).replace('.probe = xx_probe,', LOCKED.replace(' .remove = xx_down,', ''))),
    ('lock-callbacks', 5, 'static int xx_do(const struct kw_device *dev) { return kw_drv_wait(&D(dev)->wait, 100); }\n'),
    ('mandatory', 4, lambda s: s.replace('.ioctl = kw_drv_ioctl_nosup, ', '')),
    ('binding', 1, lambda s: s.replace('kw_drv_xx ', 'kw_drv_yy ')),
]


class Lint(unittest.TestCase):
    def run_on(self, text):
        d = tempfile.mkdtemp()
        try:
            for sub in ('drivers/none', 'b/none'):
                os.makedirs(os.path.join(d, sub))
            with open(os.path.join(d, 'drivers/none/xx.c'), 'w') as f:
                f.write(text)
            with open(os.path.join(d, 'b/classes.json'), 'w') as f:
                json.dump({'none': {'id': 0}}, f)
            with open(os.path.join(d, 'b/none/xx.json'), 'w') as f:
                json.dump({'compatible': 'a,b', 'driver': 'xx', 'sources': ['none/xx.c']}, f)
            roots = [os.path.join(d, 'b')]
            return lint(load_bindings(roots, load_classes(roots)), d)
        finally:
            shutil.rmtree(d)

    def test_clean_file(self):
        self.assertEqual(self.run_on(GOOD), [])
        self.assertEqual(self.run_on(body(GOOD, DOWN + ISR).replace('.probe = xx_probe,', LOCKED)), [])

    def test_every_rule(self):
        for rule, line, change in CASES:
            got = self.run_on(change(GOOD) if callable(change) else body(GOOD, change))
            self.assertTrue(any(m.startswith('drivers/none/xx.c:%d: %s: ' % (line, rule)) for m in got), (rule, got))
            self.assertTrue(all(': %s: ' % rule in m for m in got), (rule, got))

    def test_a_binding_whose_file_does_not_define_the_driver(self):
        self.assertEqual(self.run_on('int x;\n'),
                         ['drivers/none/xx.c:1: binding: binding of "xx" names this file, but it does not define kw_drv_xx'])

    def test_a_path_that_does_not_exist(self):
        roots = [os.path.join(ROOT, 'dts', 'bindings')]
        with self.assertRaisesRegex(DtError, 'no such file or directory'):
            lint(load_bindings(roots, load_classes(roots)), ROOT, [os.path.join(ROOT, 'drivers', 'nothing')])

    def test_the_drivers_of_the_tree_are_clean(self):
        roots = [os.path.join(ROOT, 'dts', 'bindings')]
        self.assertEqual(lint(load_bindings(roots, load_classes(roots), ROOT), ROOT), [])

    def test_the_synthetic_driver(self):
        """The example of every rule is clean, and each of its parts is needed for that."""
        source = os.path.join(ROOT, 'tests', 'drivers', 'core', 'regtest_drv.c')
        roots = [os.path.join(ROOT, 'dts', 'bindings'), os.path.join(ROOT, 'tests', 'drivers', 'core', 'bindings')]
        self.assertEqual(lint(load_bindings(roots, load_classes(roots), ROOT), ROOT, [source]), [])
        with open(source, encoding='utf-8') as f:
            text = f.read()
        with tempfile.TemporaryDirectory() as d:
            changed = os.path.join(d, 'x.c')
            for rule, old, new in (('wake-lock', 'kw_drv_spin_lock(&d->irq_lock)', '0'),
                                   ('lock-callbacks', '.remove = regtest_remove,', ''),
                                   ('lock-callbacks', '.suspend = regtest_suspend,', ''),
                                   ('mandatory', '.write = regtest_write,', ''),
                                   ('reg-only', 'struct regtest_data *d', 'volatile struct regtest_data *d')):
                self.assertIn(old, text)
                with open(changed, 'w', encoding='utf-8') as f:
                    f.write(text.replace(old, new))
                found, _ = lint_file(changed, 'x.c')
                self.assertTrue(found and all(': %s: ' % rule in m for m in found), (rule, found))


if __name__ == '__main__':
    unittest.main()

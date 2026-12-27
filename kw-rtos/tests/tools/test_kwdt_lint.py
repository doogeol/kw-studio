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
#include <kw/drv_os.h>
static int xx_probe(const struct kw_device *dev) { return kw_reg_read32(((const struct xx_cfg *)dev->cfg)->res.base) ? 0 : KW_ENODEV; }
const struct kw_driver kw_drv_xx = {
    .probe = xx_probe,
};
"""
WITH_TABLE = GOOD.replace('const struct kw_driver', 'const struct kw_thing_ops xx_api = { xx_go };\nconst struct kw_driver').replace(
    '.probe = xx_probe,', '.probe = xx_probe, .api = &xx_api,')
LOCKED = '.probe = xx_probe, .suspend = xx_down, .remove = xx_down,'     # what a driver with a lock names
    # 잠금이 있는 드라이버가 지정하는 항목
DOWN = 'static int xx_down(const struct kw_device *dev) { kw_drv_mutex_lock(&D(dev)->lock); kw_drv_mutex_unlock(&D(dev)->lock); return 0; }\n'
STOP = 'static void xx_quiet(const struct kw_device *dev)\n{\n    kw_drv_mutex_lock(&D(dev)->lock);\n}\n'
GO = ('static int xx_go(const struct kw_device *dev)\n{\n    int r = kw_dev_is_ready(dev) ? KW_OK : KW_ENODEV;\n\n'
      '    if (r == KW_OK)\n        r = kw_drv_mutex_lock(&D(dev)->lock);\n    return r;\n}\n')
ISR = 'static int xx_isr(const struct kw_device *dev) { kw_drv_spin_lock(&D(dev)->spin); kw_drv_wake(&D(dev)->wait); return 1; }\n'


def body(text, more):
    """The file with more code after its second line."""
    head = ''.join(text.splitlines(True)[:2])
    return head + more + text[len(head):]


CASES = [   # (rule, line the message must name, text to insert after line 2, or a function of the good file)
            # (규칙, 메시지에 표시할 줄, 2행 뒤에 삽입할 텍스트 또는 정상 파일에 적용할 함수) 순이다.
    ('reg-only', 3, 'static volatile int flag;\n'),
    ('reg-only', 3, 'static int peek(void) { return *(int *)0x40001000; }\n'),
    ('no-asm', 3, 'static void nop(void) { __asm__("nop"); }\n'),
    ('no-arch', 3, '#include <kw/arch/arm/sysreg.h>\n'),
    ('no-arch', 3, 'static void off(void) { kw_arch_irq_disable(3); }\n'),
    ('no-arch', 3, '#include <kw/drv_arch.h>\n'),
    ('wake-lock', 3, ISR.replace('kw_drv_spin_lock(&D(dev)->spin); ', '')),
    ('lock-callbacks', 5, DOWN),
    ('lock-callbacks', 5, lambda s: body(s, DOWN).replace('.probe = xx_probe,', LOCKED.replace(' .remove = xx_down,', ''))),
    ('lock-callbacks', 5, 'static int xx_do(const struct kw_device *dev) { return kw_drv_wait(&D(dev)->wait, 100); }\n'),
    ('ready-first', 9, lambda s: body(s, DOWN + GO.replace('kw_dev_is_ready(dev)', 'dev != NULL')).replace('.probe = xx_probe,', LOCKED)),
    ('mandatory', 4, lambda s: s.replace('.probe = xx_probe,', '.resume = xx_probe,')),
    ('binding', 1, lambda s: s.replace('kw_drv_xx ', 'kw_drv_yy ')),
]


class Lint(unittest.TestCase):
    def run_on(self, text, **binding):
        """The findings for drivers/none/xx.c with a binding of its own; binding: more of its keys, "class" included."""
        d = tempfile.mkdtemp()
        try:
            of_class = binding.get('class', 'none')
            for sub in ('drivers/none', 'b/' + of_class):
                os.makedirs(os.path.join(d, sub))
            with open(os.path.join(d, 'drivers/none/xx.c'), 'w') as f:
                f.write(text)
            with open(os.path.join(d, 'b/classes.json'), 'w') as f:
                json.dump({'none': {'id': 0}, 'thing': {'id': 1, 'mandatory-ops': 1}}, f)
            with open(os.path.join(d, 'b', of_class, 'xx.json'), 'w') as f:
                json.dump({'compatible': 'a,b', 'driver': 'xx', 'sources': ['none/xx.c'], **binding}, f)
            roots = [os.path.join(d, 'b')]
            return lint(load_bindings(roots, load_classes(roots)), d)
        finally:
            shutil.rmtree(d)

    def test_clean_file(self):
        self.assertEqual(self.run_on(GOOD), [])
        self.assertEqual(self.run_on(body(GOOD, DOWN + ISR).replace('.probe = xx_probe,', LOCKED)), [])
        # an operation asks before it takes the lock; suspend, remove and what they call cannot
        # 연산은 잠금을 잡기 전에 확인한다. suspend와 remove 및 이들이 호출하는 함수는 그렇게 할 수 없다.
        calls = 'static int xx_down(const struct kw_device *dev) { xx_quiet(dev); return 0; }\n'
        self.assertEqual(self.run_on(body(GOOD, STOP + calls + GO).replace('.probe = xx_probe,', LOCKED)), [])

    def test_every_rule(self):
        for rule, line, change in CASES:
            got = self.run_on(change(GOOD) if callable(change) else body(GOOD, change))
            self.assertTrue(any(m.startswith('drivers/none/xx.c:%d: %s: ' % (line, rule)) for m in got), (rule, got))
            self.assertTrue(all(': %s: ' % rule in m for m in got), (rule, got))

    def test_what_a_driver_object_names(self):
        """The table of its class under the name that the generated devices use, and the handler that the dispatch calls."""
        thing, handler = {'class': 'thing'}, {'isr': True}
        self.assertEqual(self.run_on(WITH_TABLE, **thing), [])
        self.assertEqual(self.run_on(WITH_TABLE.replace('.probe', '.isr = xx_isr, .probe'), **thing, **handler), [])
        for text, binding, what in (
                (GOOD, thing, 'kw_drv_xx does not name .api'),
                (WITH_TABLE.replace('.probe', '.resume'), thing, 'kw_drv_xx does not name .probe'),
                (WITH_TABLE.replace('&xx_api', '&other_api'), thing, 'kw_drv_xx: .api must be &xx_api: the generated'),
                (WITH_TABLE.replace('&xx_api', '&xx_api_v2'), thing, 'kw_drv_xx: .api must be &xx_api: the generated'),
                (WITH_TABLE.replace('&xx_api', 'NULL'), thing, 'kw_drv_xx: .api must be &xx_api: the generated'),
                (GOOD, handler, 'kw_drv_xx does not name .isr, but its binding has "isr": true')):
            with self.subTest(what):
                found = self.run_on(text, **binding)
                self.assertEqual(len(found), 1, found)
                self.assertIn(': mandatory: ' + what, found[0])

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
                                   ('ready-first', '    if (!kw_dev_is_ready(dev))\n        return KW_ENODEV;\n', ''),
                                   ('mandatory', '.probe = regtest_probe,', ''),
                                   ('mandatory', '.api = &regtest_api,', ''),
                                   ('mandatory', '.api = &regtest_api,', '.api = &regtest_ops,'),
                                   ('reg-only', 'struct regtest_data *d', 'volatile struct regtest_data *d')):
                self.assertIn(old, text)
                with open(changed, 'w', encoding='utf-8') as f:
                    f.write(text.replace(old, new))
                found, _ = lint_file(changed, 'x.c')
                self.assertTrue(found and all(': %s: ' % rule in m for m in found), (rule, found))


if __name__ == '__main__':
    unittest.main()

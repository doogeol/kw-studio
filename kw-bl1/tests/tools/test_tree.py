"""scripts/check_tree.py on this project, and on copies with a planted mistake."""
import os
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
import check_tree                                               # noqa: E402


class Tree(unittest.TestCase):
    def test_right(self):
        self.assertEqual(check_tree.check(ROOT), [])

    def test_violations(self):
        def remove(path):
            full = os.path.join(root, path)
            shutil.rmtree(full) if os.path.isdir(full) else os.remove(full)

        def write(path, text=''):
            os.makedirs(os.path.dirname(os.path.join(root, path)), exist_ok=True)
            with open(os.path.join(root, path), 'w') as f:
                f.write(text)
        for text, change, path in (
                ('src/: no such directory', write, 'src/a.c'),
                ('lib/: missing or empty', remove, 'lib'),
                ('drivers/spi/fast.c: no binding names', write, 'drivers/spi/fast.c'),
                ('dts/bindings/spi/xspi.json: names drivers/spi/xspi.c, which does not exist', remove, 'drivers/spi/xspi.c'),
                ('classes.json: names drivers/mmc/mmc_core.c, which does not exist', remove, 'drivers/mmc/mmc_core.c'),
                ('the class spi has no include/kw/drivers/spi.h', remove, 'include/kw/drivers/spi.h'),
                ('soc/kwref_arm_s: has no soc.dtsi', remove, 'soc/kwref_arm_s/soc.dtsi'),
                ('soc/kwref_arm: has no kw_soc.h', remove, 'soc/kwref_arm/kw_soc.h'),
                ('boards/other: has no board.cmake', write, 'boards/other/board.dts'),
                ('boards/ref_m0: has no board.dts', remove, 'boards/ref_m0/board.dts'),
                ('soc/kwref_arm/chip.h: a file of the old layout', write, 'soc/kwref_arm/chip.h')):
            with tempfile.TemporaryDirectory() as top:
                root = os.path.join(top, 'copy')
                shutil.copytree(ROOT, root, ignore=lambda _, names: {'build', '.git', '__pycache__'} & set(names))
                change(path)
                errors = [e for e in check_tree.check(root) if 'no such file' not in e]
                self.assertTrue(any(text in e for e in errors), (path, errors))
                self.assertLessEqual(len(errors), 3 if change is remove else 5, (path, errors))


if __name__ == '__main__':
    unittest.main()

#!/usr/bin/env python3
"""The generated files of the reference board ref_m3, byte by byte, with one loadable driver (golden/ref_m3_firmware/).

The pinned files were compared by a person with the specification. A change of the generator, of ref_m3, of its chip or of
a binding that it uses changes them: look at the difference, run this file with --update and put the new files into the
same commit. The .json and the report are for tools and people, but other programs read them, so they are pinned, too."""
import difflib
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), 'devicetree'))
import dt_run

GOLDEN = os.path.join(HERE, 'golden', 'ref_m3_firmware')
OF_IMAGE = 'kw/dtcfg/clk_reg.h'                   # the header of a driver with a table: this image has its own, with the size
                                                  # 테이블이 있는 드라이버 헤더다. 이 이미지에는 크기를 포함한 자체 헤더가 있다.
FROM_BINDINGS = ('kw/class.h', 'kw/dtcfg/dw_mshc.h', 'kw/dtcfg/xspmi.h')      # with and without a data area for modules
    # 모듈용 데이터 영역이 있는 경우와 없는 경우


def made():
    """{file name: text}"""
    with tempfile.TemporaryDirectory(prefix='kwdt-') as d:
        dt_run.generate(d, [os.path.join(dt_run.ROOT, 'boards', 'ref_m3', 'board.dts')], dt_run.search_path(['kwref_arm_m3', 'kwref_arm'], ['ref_m3']),
                        '--modules', 'xspmi')
        common = dt_run.headers(os.path.join(d, 'common'))
        names = [n for n in os.listdir(d) if n.startswith('devicetree_')] + [OF_IMAGE]
        return {**{name: read(os.path.join(d, name)) for name in names},
                **{name: read(os.path.join(common, name)) for name in FROM_BINDINGS}}


def read(path):
    with open(path, encoding='utf-8', newline='') as f:
        return f.read()


class Golden(unittest.TestCase):
    def test_generated_files_are_the_pinned_ones(self):
        new = made()
        self.assertEqual(sorted(os.path.basename(n) for n in new), sorted(os.listdir(GOLDEN)))
        for name, text in sorted(new.items()):
            old = read(os.path.join(GOLDEN, os.path.basename(name)))
            if text != old:
                diff = difflib.unified_diff(old.split('\n'), text.split('\n'), 'pinned', 'generated', lineterm='', n=1)
                self.fail('%s differs (--update writes it anew):\n%s' % (name, '\n'.join(list(diff)[:60])))


if __name__ == '__main__':
    if dt_run.compiler() is None:
        print('skipped: no C compiler')
        sys.exit(77)
    if '--update' in sys.argv:
        os.makedirs(GOLDEN, exist_ok=True)
        for old in os.listdir(GOLDEN):
            os.remove(os.path.join(GOLDEN, old))
        for name, text in made().items():
            with open(os.path.join(GOLDEN, os.path.basename(name)), 'w', encoding='utf-8', newline='') as f:
                f.write(text)
    else:
        unittest.main()

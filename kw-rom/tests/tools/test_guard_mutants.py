#!/usr/bin/env python3
"""kw-rom: every guard of the storage code is needed, and none of them stands alone.

usage: test_guard_mutants.py FILE USER   written by tests/CMakeLists.txt; how host_dw is compiled and linked, and host_dw_user

Takes one guard (or two) out of a copy of a source file, links the host tests with it and runs T12 and T13
(tests/subsys/test_guard.c). The ROM itself has no switch for this: there must be no way to build it without a guard.

one guard out     T12 fails: a test notices it. T13 has no forbidden access: the other guards still hold.
two guards out    T13 has a forbidden access: the judge in tests/harness/bus.c is not blind, and the two really are all there is.
ALONE             two guards have no partner that prevents the access: they test what an eMMC says about its addresses against what
                  it does. The first layer there is the word of the device, and in these tests it lies. T12 fails without them, and
                  T13 has a forbidden access in the layout named; the judge ends the start there.

A guard is found by its text. If it was changed on purpose, change it here too."""
import os
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
IMAGE, MEDIUM, STREAM = 'subsys/boot/rom_image.c', 'subsys/storage/rom_medium.c', 'subsys/stream/stream.c'
MMC, NOR = 'subsys/emmc/mmc_core.c', 'drivers/flash/spi_nor.c'
SECONDS = 1800                          # wall clock, only for a program that hangs
                                        # 실제 경과 시간으로, 프로그램이 멈췄을 때만 쓴다

# name -> [(file, text of the condition that becomes 0)]; a third text takes the place of a guard that is no condition
# 이름 -> [(파일, 0으로 바꿀 조건의 텍스트)]. 가드가 조건식이 아니면 세 번째 텍스트로 가드를 교체한다
GUARDS = {
    'R1 sizes': [(IMAGE, 'h->payload_size - 8u > max - 8u || h->sig_size > 4096u')],
    'R1 window': [(IMAGE, '''total > max || (h->load_addr & 3u) || h->load_addr - KW_DT_CODE_RAM_BASE > KW_DT_CODE_RAM_SIZE ||
        total > KW_DT_CODE_RAM_SIZE - (h->load_addr - KW_DT_CODE_RAM_BASE)''')],
    'R1 entry': [(IMAGE, '(h->entry & 3u) || h->entry - h->load_addr > h->payload_size - 8u')],
    'I slot number': [(IMAGE, 'slot > 4u')],
    'I pair': [(IMAGE, 'i > 1u')],
    'R2 slot number': [(MEDIUM, 'slot > 4u')],
    'R2 blocks': [(MEDIUM, '!span_ok(blk, n, slot_len[slot])')],
    'R3 eMMC area': [(MMC, 'area > 2u')],
    'R3 eMMC first': [(MMC, 'first - KW_ROM_LBA_FLOOR > KW_ROM_LBA_CEIL - KW_ROM_LBA_FLOOR')],
    'R3 eMMC block': [(MMC, 'blk >= KW_ROM_LBA_CEIL - first')],
    'R3 NOR first': [(NOR, 'first > KW_ROM_NOR_CEIL >> 9')],
    'R3 NOR block': [(NOR, 'blk >= (KW_ROM_NOR_CEIL >> 9) - first')],
    'R4 sum': [(IMAGE, 'total < h->payload_size')],
    'R4 window': [(IMAGE, 'total > KW_DT_CODE_RAM_SIZE || h->load_addr - KW_DT_CODE_RAM_BASE > KW_DT_CODE_RAM_SIZE - total')],
    'R4 entry': [(IMAGE, '((h->load_addr | h->entry) & 3u) || h->payload_size < 8u || h->entry - h->load_addr > h->payload_size - 8u')],
    'eMMC state': [(MMC, 'mmc_state[0] != ~mmc_state[1]')],
    'medium copy': [(MEDIUM, 'medium_is[0] != ~medium_is[1]')],
    'eMMC given up': [(MMC, 'mmc_state[1] = mmc_state[0];        /* what', '/* what')],
    'medium lost, idle': [(MEDIUM, 'kw_mmc_known()')],
    'medium lost, no clock': [(MEDIUM, 'kw_mmc_known()', '1')],
    'NOR repeat': [(MEDIUM, 'w[0] == h->magic && w[31] == h->hdr_crc')],
    'stream end': [(STREAM, 'blk >= KW_SLOT_FW >> 9')],
}
ALONE = {               # name -> (guard, layouts in which T13 has a start that shows it)
                        # 이름 -> (가드, T13의 시동 사례로 이 가드를 확인할 수 있는 배치 목록)
    'eMMC byte test': ([(MMC, '!block(dev, KW_ROM_LBA_ODD, rom_blk)')], ('boot areas', 'user area')),
    'eMMC sector test': ([(MMC, '(mmc_state[0] & BY_SECTOR) && !(lba & 511u) && block(dev, lba + 2u, dst)')], ('user area',)),
}
GUARDS['R1'] = GUARDS['R1 sizes'] + GUARDS['R1 window'] + GUARDS['R1 entry']
GUARDS['R4'] = GUARDS['R4 sum'] + GUARDS['R4 window'] + GUARDS['R4 entry']
PAIRS = (('R1', 'R2 blocks'), ('R1', 'R4'), ('R1 entry', 'R4 entry'), ('R2 blocks', 'R3 eMMC block'), ('R2 blocks', 'R3 NOR block'),
         ('R2 slot number', 'I slot number'))


def run(command):
    p = subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                       errors='replace', timeout=SECONDS)
    return p.returncode, p.stdout


class Mutants(unittest.TestCase):
    def setUp(self):
        self.read_build(BUILD)

    def read_build(self, path):
        with open(path, encoding='utf-8') as f:
            lines = [line.split('=', 1) for line in f.read().splitlines() if '=' in line]
        self.compile = [v for k, v in lines if k == 'cc'] + [v for k, v in lines if k == 'compile' and v]
        self.objects = [v for k, v in lines if k == 'object' and v]
        self.link = [v for k, v in lines if k == 'cc'] + [v for k, v in lines if k == 'link' and v]

    def results(self, *guards):
        """((exit code, output) of T12, the same of T13) without these guards."""
        return self.without(sum((GUARDS[g] for g in guards), []))

    def without(self, conditions):
        texts = {}
        for path, condition, *instead in conditions:
            if path not in texts:
                with open(os.path.join(ROOT, path), encoding='utf-8') as f:
                    texts[path] = f.read()
            self.assertEqual(texts[path].count(condition), 1, '%s: %s' % (path, condition))
            texts[path] = texts[path].replace(condition, *(instead or ['0']))
        with tempfile.TemporaryDirectory() as d:
            objects = list(self.objects)
            for path, text in texts.items():
                source = os.path.join(d, os.path.basename(path))
                with open(source, 'w', encoding='utf-8') as f:
                    f.write(text)
                code, output = run(self.compile + ['-w', '-c', source, '-o', source + '.o'])
                self.assertEqual(code, 0, output)
                at = [i for i, o in enumerate(objects) if o.replace(os.sep, '/').rsplit('.', 1)[0].endswith('/' + path)]
                self.assertEqual(len(at), 1, path)
                objects[at[0]] = source + '.o'
            program = os.path.join(d, 'host')
            code, output = run(self.link + objects + ['-o', program])
            self.assertEqual(code, 0, output)
            return run([program, 'T12']), run([program, 'T13'])

    @staticmethod
    def forbidden(output):
        """A forbidden access, one that the sanitizer stopped included: the line with the result is missing then."""
        return 'forbidden accesses' in output or '\nT13 ' not in '\n' + output

    def test_all_there(self):
        for code, output in self.results():
            self.assertEqual(code, 0, output)
            self.assertNotIn('forbidden', output)

    def test_one_out(self):
        for guard in GUARDS:
            with self.subTest(guard=guard):
                alone, through = self.results(guard)
                self.assertNotEqual(alone[0], 0, 'no test notices that it is missing')
                self.assertFalse(self.forbidden(through[1]), through[1])

    def test_two_out(self):
        for pair in PAIRS:
            with self.subTest(pair=pair):
                self.assertTrue(self.forbidden(self.results(*pair)[1][1]), 'the judge sees nothing')

    def test_alone(self):
        for layout, build in (('boot areas', BUILD), ('user area', USER)):
            self.read_build(build)
            for guard, (conditions, shown) in ALONE.items():
                with self.subTest(guard=guard, layout=layout):
                    alone, through = self.without(conditions)
                    self.assertNotEqual(alone[0], 0, 'no test notices that it is missing')
                    self.assertEqual('forbidden accesses' in through[1], layout in shown, through[1])
                    self.assertNotIn('outcome', through[1])     # nothing started, and nothing else went wrong
                                                                # 아무것도 시동하지 않았고 다른 문제도 없었다


if __name__ == '__main__':
    BUILD, USER = sys.argv.pop(1), sys.argv.pop(1)
    unittest.main(verbosity=0)

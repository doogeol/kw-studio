#!/usr/bin/env python3
"""Every guard of the storage code is needed, and none of them stands alone.

usage: test_guard_mutants.py FILE        FILE: written by tests/CMakeLists.txt; how host_dw is compiled and linked

Takes one guard (or two) out of a copy of a source file, links the host tests with it and runs T15 and T16
(tests/subsys/test_guard.c). BL1 itself has no switch for this: there must be no way to build it without a guard.

one guard out     T15 fails: a test notices it. T16 has no forbidden access: the other guards still hold.
two guards out    T16 has a forbidden access: the judge in tests/harness is not blind, and the two really are all there is.

A guard is found by its text. If it was changed on purpose, change it here too."""
import os
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
IMAGE, MEDIUM = 'subsys/boot/bl1_image.c', 'subsys/boot/bl1_medium.c'
MMC, NOR = 'drivers/mmc/mmc_core.c', 'drivers/flash/spi_nor.c'
SECONDS = 1800                          # wall clock, only for a program that hangs

# name -> [(file, text of the condition that becomes 0)]
GUARDS = {
    'R1 sizes': [(IMAGE, 'h->payload_size - 8u > max - 8u || h->sig_size > 4096u')],
    'R1 window': [(IMAGE, '''total > max || (h->load_addr & 3u) || h->load_addr - KW_DT_CODE_RAM_BASE > KW_BL1_BASE - KW_DT_CODE_RAM_BASE ||
        total > KW_BL1_BASE - h->load_addr''')],
    'R1 entry': [(IMAGE, '(h->entry & 3u) || h->entry - h->load_addr > h->payload_size - 8u')],
    'R2 slot number': [(MEDIUM, 'slot > 4u')],
    'R2 blocks': [(MEDIUM, '!span_ok(blk, n, slot_len[slot])')],
    'R3 eMMC area': [(MMC, 'area > 2u')],
    'R3 eMMC block': [(MMC, 'lba >= KW_BL1_LBA_CEIL')],
    'R3 NOR': [(NOR, '!span_ok(off, len, KW_BL1_NOR_CEIL)')],
    'R4 sum': [(IMAGE, 'total < h->payload_size')],
    'R4 window': [(IMAGE, 'total > room || h->load_addr - KW_DT_CODE_RAM_BASE > room - total')],
    'R4 entry': [(IMAGE, '((h->load_addr | h->entry) & 3u) || h->payload_size < 8u || h->entry - h->load_addr > h->payload_size - 8u')],
    'eMMC state': [(MMC, 'mmc_state[0] != ~mmc_state[1]')],
    'W1 index': [(IMAGE, 'word > 3u')],
    'W1 slot': [(MEDIUM, 'slot - 3u > 1u')],
    'W1 word': [(MEDIUM, 'off - 32u > 48u || (off & 15u)')],
    'W2 eMMC': [(MMC, '''KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT ? area - 1u > 1u || lba != 128u + 1u :
        area || (lba != 2048u + 256u + 1u && lba != 2048u + 1152u + 1u)''')],
    'W2 NOR length': [(NOR, 'len != 4u')],
    'W2 NOR place': [(NOR, '(off & 15u) || (off & 511u) - 32u > 48u || (off >> 9 != 256u + 1u && off >> 9 != 1152u + 1u)')],
}
GUARDS['R1'] = GUARDS['R1 sizes'] + GUARDS['R1 window'] + GUARDS['R1 entry']
GUARDS['R4'] = GUARDS['R4 sum'] + GUARDS['R4 window'] + GUARDS['R4 entry']
GUARDS['W1'] = GUARDS['W1 slot'] + GUARDS['W1 word']
PAIRS = (('R1', 'R4'), ('R1 entry', 'R4 entry'), ('R2 blocks', 'R3 eMMC block'), ('R2 blocks', 'R3 NOR'), ('W1', 'W2 eMMC'), ('W1', 'W2 NOR place'))


def run(command):
    # The sanitizer ends a program without the names in its report: looking them up was seen to hang.
    p = subprocess.run(command, env=dict(os.environ, ASAN_OPTIONS='symbolize=0'), stdin=subprocess.DEVNULL,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace', timeout=SECONDS)
    return p.returncode, p.stdout


class Mutants(unittest.TestCase):
    def setUp(self):
        with open(BUILD, encoding='utf-8') as f:
            lines = [line.split('=', 1) for line in f.read().splitlines() if '=' in line]
        self.compile = [v for k, v in lines if k == 'cc'] + [v for k, v in lines if k == 'compile' and v]
        self.objects = [v for k, v in lines if k == 'object' and v]
        self.link = [v for k, v in lines if k == 'cc'] + [v for k, v in lines if k == 'link' and v]

    def results(self, *guards):
        """((exit code, output) of T15, the same of T16) without these guards."""
        texts = {}
        for path, condition in sum((GUARDS[g] for g in guards), []):
            if path not in texts:
                with open(os.path.join(ROOT, path), encoding='utf-8') as f:
                    texts[path] = f.read()
            self.assertEqual(texts[path].count(condition), 1, '%s: %s' % (path, condition))
            texts[path] = texts[path].replace(condition, '0')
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
            return run([program, 'T15']), run([program, 'T16'])

    @staticmethod
    def forbidden(output):
        """A forbidden access, one that the sanitizer stopped included: the line with the result is missing then."""
        return 'forbidden accesses' in output or '\nT16 ' not in '\n' + output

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


if __name__ == '__main__':
    BUILD = sys.argv.pop(1)
    unittest.main(verbosity=0)

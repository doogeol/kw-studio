#!/usr/bin/env python3
"""Every guard of the storage code is needed, and none of them stands alone.

usage: test_guard_mutants.py FILE        FILE: written by tests/CMakeLists.txt; how host_dw is compiled and linked

Takes one guard (or two) out of a copy of a source file, links the host tests with it and runs T15 and T16
(tests/subsys/test_guard.c). BL1 itself has no switch for this: there must be no way to build it without a guard.

one guard out     T15 fails: a test notices it. T16 has no forbidden access: the other guards still hold.
two guards out    T16 has a forbidden access: the judge in tests/harness is not blind, and the two really are all there is. A place
                  that is written on the eMMC is behind three: its driver reads the record before it writes it, and R3 stops that.
ALONE             three guards have no partner that prevents the access, because the hardware is not what it says or what the board
                  needs. T15 fails without each of them. What T16 shows:
                  byte test      a sector device that says "byte" is read outside of the slots; the judge ends the start there.
                  sector test    nothing: BL1 begins no read at a block that this one is about.
                  NOR repeat     a NOR smaller than the slots: an image starts from the wrong copy, and a tried word is written
                                 that belongs to the header of another slot.

A guard is found by its text. If it was changed on purpose, change it here too."""
import os
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
IMAGE, MEDIUM, STREAM = 'subsys/boot/bl1_image.c', 'subsys/storage/bl1_medium.c', 'subsys/stream/stream.c'
MMC, NOR = 'subsys/emmc/mmc_core.c', 'drivers/flash/spi_nor.c'
SECONDS = 1800                          # wall clock, only for a program that hangs
                                        # 실제 경과 시간으로, 프로그램이 멈췄을 때만 쓴다

# name -> [(file, text of the condition that becomes 0)]; a third text takes the place of a guard that is no condition
# 이름 -> [(파일, 0으로 바꿀 조건의 텍스트)]. 가드가 조건식이 아니면 세 번째 텍스트로 가드를 교체한다
GUARDS = {
    'R1 sizes': [(IMAGE, 'h->payload_size - 8u > max - 8u || h->sig_size > 4096u')],
    'R1 window': [(IMAGE, '''total > max || (h->load_addr & 3u) || h->load_addr - KW_DT_CODE_RAM_BASE > KW_BL1_BASE - KW_DT_CODE_RAM_BASE ||
        total > KW_BL1_BASE - h->load_addr''')],
    'R1 entry': [(IMAGE, '(h->entry & 3u) || h->entry - h->load_addr > h->payload_size - 8u')],
    'I slot number': [(IMAGE, 'slot && slot - 3u > 1u')],
    'I pair': [(IMAGE, 'i > 1u')],
    'R2 slot number': [(MEDIUM, 'slot > 4u')],
    'R2 blocks': [(MEDIUM, '!span_ok(blk, n, slot_len[slot])')],
    'R3 eMMC layout': [(MMC, '(area == 0u) != (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER)')],
    'R3 eMMC area': [(MMC, 'area > 2u')],
    'R3 eMMC first': [(MMC, 'first - KW_BL1_LBA_FLOOR > KW_BL1_LBA_CEIL - KW_BL1_LBA_FLOOR')],
    'R3 eMMC block': [(MMC, 'blk >= KW_BL1_LBA_CEIL - first')],
    'R3 NOR first': [(NOR, 'first > KW_BL1_NOR_CEIL >> 9')],
    'R3 NOR block': [(NOR, 'blk >= (KW_BL1_NOR_CEIL >> 9) - first')],
    'R4 sum': [(IMAGE, 'total < h->payload_size')],
    'R4 window': [(IMAGE, 'total > room || h->load_addr - KW_DT_CODE_RAM_BASE > room - total')],
    'R4 entry': [(IMAGE, '((h->load_addr | h->entry) & 3u) || h->payload_size < 8u || h->entry - h->load_addr > h->payload_size - 8u')],
    'eMMC state': [(MMC, 'mmc_state[0] != ~mmc_state[1]')],
    'W1 index': [(IMAGE, 'word > 3u')],
    'W1 slot': [(MEDIUM, 'slot - 3u > 1u')],
    'W1 word': [(MEDIUM, 'off - 32u > 48u || (off & 15u)')],
    'W2 eMMC': [(MMC, '''KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT ? area - 1u > 1u || lba != 128u + 1u :
        area || (lba != 2048u + 256u + 1u && lba != 2048u + 1152u + 1u)''')],
    'W2 eMMC word': [(MMC, '(off & 15u) || off - 32u > 48u')],
    'W2 eMMC fresh': [(MMC, 'kw_mmc_read(dev, area, lba - 1u, 1u, rec)')],
    'W2 NOR length': [(NOR, 'len != 4u')],
    'W2 NOR place': [(NOR, '(off & 15u) || (off & 511u) - 32u > 48u || (off >> 9 != 256u + 1u && off >> 9 != 1152u + 1u)')],
    'medium copy': [(MEDIUM, 'medium_is[0] != ~medium_is[1]')],
    'eMMC given up': [(MMC, 'mmc_state[1] = mmc_state[0];        /* what', '/* what')],
    'medium lost, idle': [(MEDIUM, 'kw_mmc_known()')],
    'medium lost, no clock': [(MEDIUM, 'kw_mmc_known()', '1')],
    'W2 eMMC damaged': [(MMC, '''if (damaged())
        goto fail;                      /* asked''', '/* asked')],
    'stream end': [(STREAM, 'blk >= KW_SLOT_FW >> 9')],
}
ALONE = {               # name -> (guard, whether T16 has a forbidden access, whether an image starts or a word is written)
                        # 이름별로 (보호 검사, T16의 금지된 접근 여부, 이미지 시작 또는 워드 기록 여부)를 둔다.
    'eMMC byte test': ([(MMC, '!block(dev, KW_BL1_LBA_ODD, bl1_blk)')], True, False),
    'eMMC sector test': ([(MMC, '(mmc_state[0] & BY_SECTOR) && !(lba & 511u) && block(dev, lba + 1u, dst)')], False, False),
    'NOR repeat': ([(MEDIUM, 'w[0] == h->magic && w[31] == h->hdr_crc')], True, True),
}
GUARDS['R1'] = GUARDS['R1 sizes'] + GUARDS['R1 window'] + GUARDS['R1 entry']
GUARDS['R4'] = GUARDS['R4 sum'] + GUARDS['R4 window'] + GUARDS['R4 entry']
GUARDS['W1'] = GUARDS['W1 slot'] + GUARDS['W1 word']
PAIRS = (('R1', 'R4'), ('R1 entry', 'R4 entry'), ('R2 blocks', 'R3 eMMC block'), ('R2 blocks', 'R3 NOR block'),
         ('R2 slot number', 'I slot number'), ('W1', 'W2 eMMC', 'R3 eMMC first'), ('W1', 'W2 eMMC word'), ('W1', 'W2 NOR place'))


def run(command):
    # The sanitizer ends a program without the names in its report: looking them up was seen to hang.
    # 이름 조회 중 멈춘 적이 있어 새니타이저는 보고서에 이름을 넣지 않고 프로그램을 종료한다.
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

    def test_alone(self):
        for guard, (conditions, shown, goes_on) in ALONE.items():
            with self.subTest(guard=guard):
                alone, through = self.without(conditions)
                self.assertNotEqual(alone[0], 0, 'no test notices that it is missing')
                self.assertEqual('forbidden accesses' in through[1], shown, through[1])
                self.assertEqual('it was not refused' in through[1] or 'it was written' in through[1], goes_on, through[1])


if __name__ == '__main__':
    BUILD = sys.argv.pop(1)
    unittest.main(verbosity=0)

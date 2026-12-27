#!/usr/bin/env python3
"""The partition layer as machine code, and the partitions of the reference boards against the boot contract.

The machine code needs arm-none-eabi-gcc; without one its cases are skipped."""
import os
import re
import subprocess
import sys
import tempfile
import unittest

from test_driver_headers import Compile
from tooltest import ROOT

sys.path[:0] = [os.path.join(ROOT, 'tests', 'devicetree'), os.path.join(ROOT, 'scripts')]
import dt_run                                                                                           # noqa: E402
from kwcli import boards, run                                                                           # noqa: E402

LAYER = 'subsys/storage/kw_storage.c'
CALLS = ('kw_part_erase', 'kw_part_find', 'kw_part_geometry', 'kw_part_read', 'kw_part_sync', 'kw_part_write',
         'kw_blockdev_from_partition')
EMMC = {'kw_emmc_read', 'kw_emmc_write', 'kw_emmc_sync', 'kw_emmc_get_info', 'kw_emmc_quiesce'}
TABLES = {'kw_partitions', 'kw_storage', 'kw_storage_class'}
DEVICES = {'kw_devices', 'kw_dev_class'}
GUARD = {'kw_guard_trip'}                           # the second check behind the window (kw/guard.h)
                                                    # 허용 구간 뒤의 두 번째 검사다(kw/guard.h).
ATOMIC = {'kw_atomic_rmw', 'kw_atomic_load'}        # what is known of a partition is a bit; on a CPU that has no such instruction
                                                    # 파티션에 관해 아는 정보는 한 비트다. 해당 명령이 없는 CPU의 경우다.


class Layer(Compile):
    def setUp(self):
        super().setUp()
        self.expect(self.run_tool('kwdtgen.py', 'bindings', '-b', os.path.join(ROOT, 'dts', 'bindings'), '-o', self.path('gen')), 0)

    def layer(self, kind, partitions, flash=0, block=0, mmc=0):
        """The object of an image with these numbers of devices per class."""
        self.write('devicetree_generated.h', f'''#include <kw/class.h>
#include <kw/device.h>
#include <kw/partition.h>
#define KW_DT_NUM_DEVICES 9
#define KW_DT_NUM_PARTITIONS {partitions}
#define KW_DT_CLASS_FLASH {flash}
#define KW_DT_CLASS_BLOCK {block}
#define KW_DT_CLASS_MMC {mmc}
extern const struct kw_device *const kw_devices[KW_DT_NUM_DEVICES];
extern const uint8_t kw_dev_class[KW_DT_NUM_DEVICES];
''' + ('''extern const struct kw_partition kw_partitions[KW_DT_NUM_PARTITIONS];
extern const struct kw_device *const kw_storage[4];
extern const uint8_t kw_storage_class[4];
''' if partitions else ''))
        return self.accepted(kind, LAYER, f'-I{self.path("")}', f'-I{self.path("gen")}', '-DKW_CFG_STORAGE=1',
                             f'-DKW_CFG_EMMC={int(mmc > 0)}')

    def undefined(self, obj):
        text = subprocess.run(['arm-none-eabi-nm', '-u', obj], capture_output=True, text=True, check=True).stdout
        return {name for name in text.split() if name.startswith('kw_')}

    def jumps(self, code):
        """Calls through a pointer: blx, and bx or a load of pc that is no return."""
        return len([i for i in code if re.match(r'blx r', i) or re.match(r'bx (?!lr)', i)])

    def test_an_image_refers_to_its_own_classes_only(self):
        for kind in ('cortex-m0', 'cortex-m3'):
            with self.subTest(kind=kind):
                def names(**classes):
                    return self.undefined(self.layer(kind, 2, **classes)) - ATOMIC
                self.assertEqual(names(flash=1), TABLES | GUARD)
                self.assertEqual(names(block=1), TABLES | GUARD | DEVICES | {'kw_dev_get', 'kw_dev_put'})
                self.assertEqual(names(mmc=1), TABLES | GUARD | DEVICES | EMMC)
                self.assertEqual(names(flash=1, mmc=1), TABLES | GUARD | DEVICES | EMMC)

    def test_an_image_without_partitions(self):
        for kind in ('cortex-m0', 'cortex-m3'):
            with self.subTest(kind=kind):
                obj = self.layer(kind, 0, flash=1)
                self.assertEqual(self.undefined(obj), set())
                self.assertLessEqual({*CALLS, 'kw_storage_sync_all'}, set(self.sizes(obj)))
                self.assertEqual(self.undefined(self.layer(kind, 0, block=1, mmc=1)),
                                 DEVICES | {'kw_dev_get', 'kw_dev_put', 'kw_emmc_quiesce'})

    def test_one_jump(self):
        """From a call of the layer to the driver: one call through the table of the device, and in front of it one call of the
        window check. GCC merges the jumps of two classes whose operation has the same slot."""
        for kind in ('cortex-m0', 'cortex-m3'):
            for name, classes in (('flash', {'flash': 1}), ('block', {'block': 1}), ('both', {'flash': 1, 'block': 1})):
                with self.subTest(kind=kind, name=name):
                    code = self.functions(self.layer(kind, 2, **classes))
                    for call in ('kw_part_read', 'kw_part_write'):
                        self.assertIn(self.jumps(code[call]), range(1, len(classes) + 1), code[call])
                        self.assertLessEqual(len([i for i in code[call] if re.match(r'bl ', i)]), 1, code[call])


class Boards(unittest.TestCase):
    # Medium: (area, first byte, bytes) of the slots 1 to 4, from section 3 of the boot contract.
    # 매체별로 부트 규약 3절에 나온 slot 1~4의 (영역, 첫 바이트, 바이트 수)를 둔다.
    BL1, FIRMWARE = 0x10000, 0x70000
    SLOTS = {'mmc': ((1, 0, BL1), (2, 0, BL1), (1, 0x10000, FIRMWARE), (2, 0x10000, FIRMWARE)),
             'flash': ((0, 0, BL1), (0, 0x10000, BL1), (0, 0x20000, FIRMWARE), (0, 0x90000, FIRMWARE))}

    def test_slots(self):
        """Every reference board has the four slots where the ROM looks for them, and the firmware can renew all of them."""
        seen = []
        for board in boards.load(run.Context(ROOT)).values():
            if not board.name.startswith('ref_'):
                continue
            files = [f for f in (os.path.join(ROOT, 'boards', b, 'board.dts') for b in board.chain) if os.path.exists(f)]
            with self.subTest(board.name), tempfile.TemporaryDirectory() as out:
                dt_run.generate(out, files[:1], dt_run.search_path(board.soc_chain, board.chain))
                with open(os.path.join(out, 'devicetree_generated.c'), encoding='utf-8') as f:
                    text = f.read()
                with open(os.path.join(out, 'devicetree_generated.h'), encoding='utf-8') as f:
                    unit = int(re.search(r'KW_DT_SLOT_UNIT\s+(\d+)u', f.read())[1])
                rows = {}
                for m in re.finditer(r'\.start = (\w+)u, \.count = (\w+)u, \.storage = \w+, \.hw_part = (\d), \.flags = (\w+), '
                                     r'\.index = (\d+)', text):
                    rows[int(m[5])] = (int(m[3]), int(m[1], 16) * unit, int(m[2], 16) * unit, m[4])
                medium = 'mmc' if unit == 512 else 'flash'
                self.assertEqual([rows[n] for n in (1, 2, 3, 4)], [(*slot, 'KW_PART_GUARDED') for slot in self.SLOTS[medium]])
                seen.append(medium)
        self.assertEqual(set(seen), {'mmc', 'flash'})


if __name__ == '__main__':
    unittest.main()

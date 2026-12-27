#!/usr/bin/env python3
"""The updater (subsys/boot/kw_update.c) as machine code, and what stops its build.

The slots of a board are compared with the boot contract by the compiler: each case here is a devicetree header as the
generator writes it, with one thing wrong. The machine code needs arm-none-eabi-gcc; without one its cases are skipped."""
import os
import subprocess
import sys
import unittest

from test_driver_headers import Compile, cores
from tooltest import ROOT

sys.path.append(os.path.join(ROOT, 'tests', 'emu'))
import ratchet                                                                  # noqa: E402

UPDATER = 'subsys/boot/kw_update.c'
# Contract section 3: unit, then START, COUNT and HWPART of slot 1 to 4.
# 규약 3절의 단위와 slot 1~4의 START, COUNT, HWPART 순이다.
NOR = 1, [(0x00000, 0x10000, 0), (0x10000, 0x10000, 0), (0x20000, 0x70000, 0), (0x90000, 0x70000, 0)]
BOOT = 512, [(0, 128, 1), (0, 128, 2), (128, 896, 1), (128, 896, 2)]
USER = 512, [(2048, 128, 0), (2176, 128, 0), (2304, 896, 0), (3200, 896, 0)]
MEDIA = {'nor': NOR, 'boot areas': BOOT, 'user area': USER}
CHIP = ('-DKW_DT_CODE_RAM_BASE=0x10000000u', '-DKW_DT_CODE_RAM_SIZE=0x20000u', '-DKW_DT_LOADER_RAM_SIZE=0x4000u')
IDENTITY = ('-DKW_BOOT_CHIP_ID=0x4B01', '-DKW_BOOT_BOARD_ID=0x0001', '-DKW_BOOT_CPU_ACCEPT=0xAu')
MOST = {'cortex-m0': 4500, 'cortex-m3': 4500}           # bytes of code with GCC 13.3, on any medium
                                                        # GCC 13.3을 쓸 때 모든 매체에 적용되는 코드 바이트 수


class Updater(Compile):
    def setUp(self):
        super().setUp()
        self.expect(self.run_tool('kwdtgen.py', 'bindings', '-b', os.path.join(ROOT, 'dts', 'bindings'), '-o', self.path('gen')), 0)

    def flags(self, medium, more=()):
        unit, slots = medium
        rows = [f'#define KW_DT_SLOT_UNIT {unit}u']
        for n, slot in enumerate(slots, 1):
            if slot is not None:
                rows += [f'#define KW_DT_SLOT{n}_{name} {value:#x}u' for name, value in zip(('START', 'COUNT', 'HWPART', 'GUARD'), (*slot, n - 1))]
        self.write('devicetree_generated.h', '\n'.join(['''#include <kw/class.h>
#include <kw/device.h>
#include <kw/partition.h>
#define KW_DT_NUM_DEVICES 2
#define KW_DT_NUM_PARTITIONS 4''', f'#define KW_DT_CLASS_FLASH {int(unit == 1)}', f'#define KW_DT_CLASS_MMC {int(unit != 1)}',
                                                       '#define KW_DT_CLASS_BLOCK 0', *rows, '''
extern const struct kw_device *const kw_devices[KW_DT_NUM_DEVICES];
extern const uint8_t kw_dev_class[KW_DT_NUM_DEVICES];
extern const struct kw_partition kw_partitions[KW_DT_NUM_PARTITIONS];
extern const struct kw_device *const kw_storage[1];
extern const uint8_t kw_storage_class[1];''', '']))
        return (f'-I{self.path("")}', f'-I{self.path("gen")}', '-DKW_CFG_BOOT=1', '-DKW_CFG_STORAGE=1', '-DKW_CFG_UPDATE=1',
                f'-DKW_CFG_EMMC={int(unit != 1)}', '-DKW_BOOT_SHARE_BASE=0x20000000', *CHIP, *more)

    def changed(self, medium, n, **fields):
        """The medium with other numbers for slot n; n alone: without that slot."""
        unit, slots = medium
        slots = list(slots)
        start, count, area = slots[n - 1]
        slots[n - 1] = (fields.get('start', start), fields.get('count', count), fields.get('area', area)) if fields else None
        return unit, slots

    def test_every_cpu_and_medium(self):
        """The two media of an eMMC differ in constants only: one of them for the CPU kinds that no size is kept for."""
        for name, medium in MEDIA.items():
            for kind in ('cortex-m3', 'cortex-m0', 'cortex-m4f', 'cortex-m7fd', 'rv32imc', 'host'):
                if medium is USER and kind not in MOST:
                    continue
                with self.subTest(medium=name, kind=kind):
                    self.accepted(kind, UPDATER, *self.flags(medium, IDENTITY))
        for more in (('-DKW_CFG_BOOT_ROLLBACK=1',), ('-DKW_CFG_BOOT_NO_RETAINED_RAM=1',), cores(2)):
            with self.subTest(more=more):
                self.accepted('cortex-m3', UPDATER, *self.flags(NOR, (*IDENTITY, *more)))

    def test_size(self):
        for name, medium in MEDIA.items():
            for kind, most in MOST.items():
                with self.subTest(medium=name, kind=kind):
                    obj = self.accepted(kind, UPDATER, *self.flags(medium, IDENTITY))
                    text = subprocess.run(['arm-none-eabi-size', obj], capture_output=True, text=True, check=True).stdout
                    code, data, bss = map(int, text.splitlines()[1].split()[:3])
                    if os.environ.get('KW_SHOW_SIZES'):
                        print(f'{kind} {name}: code {code}, data {data}, bss {bss}')
                    self.assertLessEqual(code, ratchet.limit(most))
                    self.assertLessEqual(data + bss, 564)

    def test_layout(self):
        self.write('layout.c', '''#include <stddef.h>
#include <kw/update.h>
_Static_assert(sizeof(struct kw_update) == 660, "");
_Static_assert(sizeof(struct kw_update_slot) == 24, "");
''')
        self.accepted('cortex-m3', self.path('layout.c'), *self.flags(NOR, IDENTITY))
        self.accepted('cortex-m0', self.path('layout.c'), *self.flags(NOR, IDENTITY))

    def test_places(self):
        """A devicetree that puts a slot elsewhere than the ROM looks stops the build and names the slot."""
        for name, medium in MEDIA.items():
            for n in range(1, 5):
                start, count, area = medium[1][n - 1]
                for wrong in (dict(start=start + 1), dict(count=count - 1), dict(area=area ^ 3)):
                    with self.subTest(medium=name, slot=n, wrong=wrong):
                        self.rejected('cortex-m3', UPDATER, f'slot {n} is not where boot contract 3 puts it',
                                      *self.flags(self.changed(medium, n, **wrong), IDENTITY))

    def test_what_is_missing(self):
        for n in (1, 2):                                # a board whose BL1 is never updated
                                                        # BL1을 갱신하지 않는 보드
            self.accepted('cortex-m3', UPDATER, *self.flags(self.changed(BOOT, n), IDENTITY))
        for n in (3, 4):
            self.rejected('cortex-m3', UPDATER, 'KW_CFG_UPDATE=1 needs the partitions with kw,index 3 and 4 in the devicetree',
                          *self.flags(self.changed(NOR, n), IDENTITY))
        self.rejected('cortex-m3', UPDATER, 'KW_CFG_UPDATE=1 needs the identity of the build', *self.flags(NOR))
        for option in ('BOOT', 'STORAGE'):
            self.rejected('cortex-m3', UPDATER, 'KW_CFG_UPDATE=1 needs KW_CFG_BOOT=1 and KW_CFG_STORAGE=1',
                          *self.flags(NOR, (*IDENTITY, f'-UKW_CFG_{option}', f'-DKW_CFG_{option}=0')))


if __name__ == '__main__':
    unittest.main()

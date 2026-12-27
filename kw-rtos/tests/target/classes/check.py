#!/usr/bin/env python3
"""The firmwares of this directory against the sources.

  check.py ROOT IMAGES MODULES

- Every name that a class core or a subsystem of the two firmwares exports is in the table of one of them, and the class of every
  device has a group for programs there.
- A program built for the firmware with all options off fits the one with all options on. A program that switches a clock fits
  only a firmware with loadable drivers.
- Without the driver model no source and no function of a driver is left, whatever the options of the classes say.

Exit status: 0 good, 1 bad."""
import json
import os
import re
import subprocess
import sys

LINE = re.compile(r'^KW_EXPORT(?:_THIN|_AS|_ATTR)?\((\w+), *(\w+)', re.M)
OF_DRIVERS = re.compile(r'^(kw_drv_\w+|kw_dev_(?!init$)\w+|kw_(serial|i2c|spi|spmi|flash|block|dma|emmc|mmc|hwtimer|wdt|clkdev|part)_\w+|\w+_api)$')


def read(*path):
    with open(os.path.join(*path), encoding='utf-8') as f:
        return f.read()


def main(root, images, modules):
    sys.path.insert(0, os.path.join(root, 'scripts'))
    from kwemu.elf import Elf
    bad = []
    exports = {n: json.loads(read(images, n, 'exports.json')) for n in ('classes', 'classes_options')}
    table = {(e['group'], e['name']) for d in exports.values() for e in d['exports']}

    lines = set()
    for name in exports:
        for source in read(images, name, 'sources.txt').split():
            path = os.path.relpath(source, root) if os.path.isabs(source) else source
            if path.startswith(('drivers/', 'subsys/emmc/', 'subsys/storage/')):
                lines |= set(LINE.findall(read(root, path)))
    # Inline functions without a data cache: only the boards with a Cortex-M7 export them.
    # 데이터 캐시가 없으면 인라인 함수다. Cortex-M7 보드만 이 함수들을 내보낸다.
    lines -= {('device_drv', n) for n in ('kw_dma_unmap', 'kw_dma_sync_for_cpu', 'kw_dma_sync_for_device')}
    bad += [f'group {g}: {n} is in no table' for g, n in sorted(lines - table)]
    if len(lines) < 100:
        bad.append(f'only {len(lines)} lines with KW_EXPORT in the sources of the images')

    # The table is in the image, and with it every function that a program does not call here.
    # 표가 이미지에 들어가므로 여기서 프로그램이 호출하지 않는 함수도 모두 들어간다.
    for name, d in exports.items():
        have = Elf(os.path.join(images, name, name + '.elf')).symbols
        bad += [f'{name}: {e["target"]} is not in the image' for e in d['exports'] if e['kind'] == 'func' and e['target'] not in have]

    counts = dict(re.findall(r'^#define KW_DT_CLASS_(\w+)\s+(\d+)', read(images, 'classes', 'gen', 'devicetree_generated.h'), re.M))
    classes = [c for c, row in json.loads(read(root, 'dts/bindings/classes.json')).items() if 0 < row['id'] < 250]
    groups = {g for g, _ in table}
    seen = [c for c in classes if int(counts[c.upper()])]
    bad += [f'class {c} has a device, but there is no group {c}' for c in seen if c not in groups]
    # A class without a device here has no driver in the tree either.
    # 여기서 장치가 없는 클래스는 트리에도 드라이버가 없다.
    for c in set(classes) - set(seen):
        folder = os.path.join(root, 'dts/bindings', c)
        if os.path.isdir(folder) and os.listdir(folder):
            bad.append(f'class {c} has a binding, but no device in classes.overlay.dts')

    for module, image, refused in (('class_user', 'classes', None), ('class_user', 'classes_options', None),
                                   ('class_gate', 'classes', None), ('class_gate', 'classes_options', 'kw_clkdev_enable')):
        r = subprocess.run([sys.executable, '-B', os.path.join(root, 'scripts', 'kwmod.py'), 'check',
                            '--keys', os.path.join(images, image, 'sdk', 'exports.keys'),
                            '--built', os.path.join(images, 'classes', 'sdk', 'exports.keys'), os.path.join(modules, module + '.kwm')],
                           capture_output=True, text=True, timeout=60)
        said = (r.stdout + r.stderr).strip()
        if (r.returncode != 0) != bool(refused) or refused and refused not in said:
            bad.append(f'{module} in {image}: status {r.returncode}, expected {refused or 0}: {said[:300]}')

    left = [s for s in read(images, 'classes_none', 'sources.txt').split() if re.search(r'(^|/)drivers/(?!core/)', os.path.relpath(s, root)
            if os.path.isabs(s) else s)]
    bad += [f'without the driver model: source {s}' for s in left]
    defined = list(Elf(os.path.join(images, 'classes_none', 'classes_none.elf')).symbols)
    if len(defined) < 50:
        bad.append(f'classes_none: only {len(defined)} symbols')
    bad += [f'without the driver model: symbol {s}' for s in defined if OF_DRIVERS.match(s)]
    for line in bad:
        print('  ' + line)
    print(f'{"FAILED" if bad else "ok    "} {len(lines)} exported names, {len(seen)} classes')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(*sys.argv[1:]))

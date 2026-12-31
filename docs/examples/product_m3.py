#!/usr/bin/env python3
"""Build isolated Cortex-M3 example boards and verify an actual RTOS shell on simulated SPI NOR."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
CHIP = '0x4b03'


def copy_project(project, out):
    source = ROOT / project
    target = out / project

    def ignore(directory, names):
        skip = {'.git', '__pycache__', '.venv', '.cache'}
        if Path(directory) == source:
            skip.add('build')
        return set(names) & skip

    shutil.copytree(source, target, ignore=ignore, symlinks=True)
    return target


def change(path, old, new):
    text = path.read_text(encoding='utf-8')
    if text.count(old) != 1:
        raise ValueError(f'check the board example in {path} before porting {old!r}')
    path.write_text(text.replace(old, new), encoding='utf-8')


def port_loader(project, out, direct):
    folder = copy_project(project, out)
    boards = folder / 'boards'
    port = boards / 'custom_m3'
    shutil.copytree(boards / 'custom_m0', port)
    config = 'set(KW_BOARD_BASE ref_m3)\nset(KW_BOARD_MAIN main.c)\nset(KW_BOARD_SOURCES boot.c)\n'
    if project == 'kw-bl1':
        config += 'set(KW_BOARD_CONFIG KW_CFG_BL1_TRIALS=2)\n'
        tree = (boards / 'ref_m3_n' / 'board.dts').read_text(encoding='utf-8')
        tree += '\n/ { chosen { kw,recovery-uart = &uart0; }; };\n&uart0 { status = "okay"; };\n'
        (port / 'board.dts').write_text(tree, encoding='utf-8')
    elif direct:
        change(port / 'kw_board.h', '#endif', '#define PRODUCT_FW_ONLY 1\n#endif')
    (port / 'board.cmake').write_text(config, encoding='utf-8')
    header = port / 'kw_board.h'
    header.write_text(header.read_text().replace('KW_BOARD_CUSTOM_M0_H', 'KW_BOARD_CUSTOM_M3_H'))
    change(port / 'boot.c', 'out->cpu = 1;', 'out->cpu = 3;')
    change(port / 'pack.py', '0x4b01', CHIP)
    for path in (port / 'boot.c', port / 'pack.py'):
        path.write_text(path.read_text().replace('Cortex-M0', 'Cortex-M3').replace('custom_m0', 'custom_m3'))
    return folder


def build(folder, board, target):
    directory = folder / 'build' / board
    command = ['cmake', '-S', '.', '-B', directory, '-G', 'Ninja', '-DKW_BOARD=' + board]
    if board == 'custom_m3':
        command += ['-DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake']
    elif os.environ.get('KW_TEST_LOCK'):
        command += ['-DKW_TEST_LOCK:FILEPATH=' + os.environ['KW_TEST_LOCK']]
    subprocess.run(command, cwd=folder, check=True)
    subprocess.run(['cmake', '--build', directory, '--target', target, '-j', '1'], cwd=folder, check=True)
    return directory


def run(parent, with_bl1):
    parent = parent.resolve(strict=True)
    for project in ('kw-rtos', 'kw-rom', 'kw-bl1'):
        if ROOT / project in (parent, *parent.parents):
            raise ValueError('choose a work directory outside all three projects')
    out = Path(tempfile.mkdtemp(prefix='product-m3-', dir=parent))
    print('Work directory', out, flush=True)
    # The application and the factory fallback use the same binary. Both must protect slot 4.
    rtos = copy_project('kw-rtos', out)
    with (rtos / 'boards/ref_m3_n/board.dts').open('a', encoding='utf-8') as dts:
        dts.write('\n&nor0 { partitions { partition@90000 { read-only; }; }; };\n')
    fw = build(rtos, 'ref_m3_n', 'boot_shell') / 'images/boot_shell/boot_shell'
    args = [sys.executable, '-B', ROOT / 'chain-test/product_shell.py',
            '--fw', fw.with_suffix('.img'), '--check-read-only']
    projects = [('kw-rom', 'rom_bin', '--rom', 'rom.bin')]
    if with_bl1:
        projects.append(('kw-bl1', 'image', '--bl1', 'bl1.img'))
    product = None
    for project, target, option, filename in projects:
        loader = port_loader(project, out, direct=not with_bl1)
        args += [option, build(loader, 'custom_m3', target) / filename]
        packed = out / (project + '.prd')
        subprocess.run([sys.executable, '-B', loader / 'boards/custom_m3/pack.py',
                        fw.with_suffix('.bin'), packed, '--block', '2'], check=True)
        if product and packed.read_bytes() != product.read_bytes():
            raise ValueError('the two packers produced different PRD1 records')
        product = packed
    subprocess.run(args + ['--product', product], check=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True, help='existing external work directory for new isolated builds')
    parser.add_argument('--with-bl1', action='store_true', help='also build BL1 and test one-shot selection')
    args = parser.parse_args()
    try:
        run(args.out, args.with_bl1)
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        sys.exit(f'FAIL  {exc}')

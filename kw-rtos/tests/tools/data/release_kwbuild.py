"""Stands in for scripts/kwbuild.py in the tests of `kw release` (test_release.py): leaves in no time what a build leaves.

RELEASE_TOOLS   directory of the tool tests
RELEASE_LOG     file that gets the arguments and the environment of every call, one line of JSON each
RELEASE_PLANT   mistakes: length (a byte of the .bin depends on the length of the path), late (a file that is not in the release
                depends on it), path (an option file names the directory), info (the image has the facts of another build),
                fail (the build ends with status 1), orphan (the module belongs to an image that is not named)"""
import argparse
import json
import os
import shutil
import struct
import subprocess
import sys

sys.path.insert(0, os.environ['RELEASE_TOOLS'])
from test_kwimg import CODE, firmware  # noqa: E402

from kwcli.ident import MAGIC, NOTE  # noqa: E402

SOURCE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KEYS = ('load', 'ram', 'code', 'rodata', 'data', 'bss', 'stacks', 'noinit', 'shared')
FACTS = '''#define KW_DT_CODE_RAM_BASE   0x10000000   /* /memory@10000000 */
#define KW_DT_CODE_RAM_SIZE   0x00020000
#define KW_DT_DATA_RAM_BASE   0x20000000   /* /memory@20000000 */
#define KW_DT_DATA_RAM_SIZE   0x00010000
#define KW_DT_LOADER_RAM_SIZE 0x00004000   /* end of the code RAM: left to the loader (kw,loader-ram-size) */
'''


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--boards')
    p.add_argument('--source', default=SOURCE)
    p.add_argument('--root', action='append')
    p.add_argument('--target', action='append', default=[])
    p.add_argument('--require-all', action='store_true')
    p.add_argument('-D', dest='define', action='append', default=[])
    p.add_argument('-j')
    a = p.parse_args()
    plant = os.environ.get('RELEASE_PLANT', '').split()
    with open(os.environ['RELEASE_LOG'], 'a') as f:
        f.write(json.dumps({'args': sys.argv[1:], 'env': dict(os.environ), 'source': a.source}) + '\n')
    if 'fail' in plant:
        return 1
    define = dict(d.split('=', 1) for d in a.define)
    with open(os.path.join(SOURCE, 'lib', 'text.c'), 'rb') as f:
        text = f.read()                             # a changed source changes the image
                                                    # 소스가 바뀌면 이미지도 바뀐다.
    for board in a.boards.split(','):
        tree = os.path.join(a.source, 'build', board + ('' if shutil.which('ninja') else '-make'))
        number = 9 if board == 'other' else 1

        def put(name, data):
            path = os.path.join(tree, name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'wb') as f:
                f.write(data if isinstance(data, bytes) else data.encode())
            return path

        put('CMakeCache.txt', f'CMAKE_C_COMPILER:FILEPATH={os.environ["RELEASE_CC"]}\n')
        for image in [t for t in a.target if t != 'plugin'] or ['app', 'second']:
            top = f'images/{image}'
            version = int(define['KW_CFG_BOOT_VERSION']) + ('info' in plant)
            flags = 0 if 'clean' in plant else int(os.environ['KW_SOURCE_FLAGS']) | 4 * ('no_source' in plant)
            info = struct.pack('<IBBHIIIHHI', MAGIC, 28, 1, flags, 0x100, version,
                               int(os.environ['KW_SOURCE_ID'][:8], 16), number, 2, 1000)
            code = CODE + info + NOTE + bytes(range(20)) + image.encode().ljust(16, b'\0') + text.ljust(64, b'\0')[:64]
            elf = put(f'{top}/{image}.elf', firmware(code))
            put(f'{top}/{image}.bin', code + (b'%d' % len(SOURCE) if 'length' in plant else b''))
            subprocess.run([sys.executable, '-B', os.path.join(SOURCE, 'scripts', 'kwimg.py'), 'pack', elf, '-o', elf[:-3] + 'img',
                            '--version', define['KW_CFG_BOOT_VERSION'], '--cpu', 'cortex-m0', '--id', f'{number}:2', '--id', f'{number}:3',
                            '--min-bl1', '5', '--rollback', '6', '--code-ram', '0x10000000:0x20000', '--loader-size', '0x4000'], check=True)
            put(f'{top}/{image}.map', f'LOAD {a.source}/build/x.obj\nLOAD {os.path.dirname(os.environ["RELEASE_CC"])}/../lib/libgcc.a\n')
            put(f'{top}/kw_autoconf.h', f'/* {board if board == "other" else ""} {SOURCE if "path" in plant else ""} */\n')
            put(f'{top}/gen/devicetree_generated.json', '{}\n')
            put(f'{top}/gen/devicetree_facts.h', FACTS)
            sizes = {k: n for n, k in enumerate(KEYS)}
            put(f'{top}/size.json', json.dumps({
                'format': 1, 'image': image, 'board': board, 'cpu': 'cortex-m0', 'placeholder': board == 'other', 'sizes': sizes,
                'room': {'load': 100, 'ram': 100}, 'limits': [{'key': 'load', 'used': len(SOURCE) if 'late' in plant else 1, 'limit': 100}]}))
        put('images/app/sdk/exports.keys', 'keys\n')
        put('images/app/sdk/include/kw/x.h', '/* x */\n')
        if 'plugin' in a.target or not a.target:
            put('plugin/plugin.kwm', 'KW module')
            put(f'images/{"second" if "orphan" in plant else "app"}/modules/plugin.size.json', json.dumps({
                'format': 1,
                'module': 'plugin', 'board': board, 'cpu_kind': 1, 'sizes': {'file': 9, 'ram': 4, 'image': 4, 'bss': 0, 'stack': 0},
                'limits': [{'key': 'file', 'used': 9, 'limit': 100}]}))
    return 0


if __name__ == '__main__':
    sys.exit(main())

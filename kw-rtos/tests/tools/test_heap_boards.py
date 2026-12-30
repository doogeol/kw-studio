#!/usr/bin/env python3
"""The system heap on a board whose devicetree has one code RAM and three pieces of data RAM, and on a board derived from it
that changes the pieces and nothing else (tests/target/heap/boards): every byte of the RAM of the chip is in the image, in
the heap, kept out by name or lost by name, and the firmware finds the same numbers when it runs on QEMU.

  test_heap_boards.py [--out DIR]       (DIR keeps the build trees)

Exit status: 0 good, 1 bad, 77 something is missing: cmake, make, arm-none-eabi-gcc, qemu-system-arm."""
import json
import os
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
from kwelf import Elf                                                           # noqa: E402

OUT = None
FLAGS = {1: 'kw,heap = "off"', 2: 'kw,no-dma', 4: 'kw,one-core', 8: 'kw,lost-in-sleep'}
# What the devicetrees say. ram: (base, size) of every RAM; whole: pieces of the heap that have nothing of the image in them;
# out: what stays out, and why; lost: bytes of these RAMs at an address or of a size that is no multiple of 8.
# devicetree의 정보다. ram은 각 RAM의 (시작 주소, 크기), whole은 이미지가 전혀 들어 있지 않은 힙 조각, out은 제외된 부분과 이유다.
# lost는 이 RAM에서 주소나 크기가 8의 배수가 아니어서 잃는 바이트다.
BOARDS = {
    'heap_m3': {'ram': [(0, 0x20000), (0x20000000, 0x9000), (0x20010000, 0x3000), (0x21000005, 0x1003)],
                'whole': [(0x20010000, 0x20013000), (0x21000008, 0x21001008)], 'out': [], 'lost': 3},
    'heap_m3_r2': {'ram': [(0, 0x20000), (0x20000000, 0x9000), (0x20020008, 0x100), (0x21000005, 0x1003), (0x21002000, 0x1800)],
                   'whole': [(0x1F400, 0x20000), (0x20020008, 0x20020108), (0x21002000, 0x21003800)],
                   'out': [(0x1F000, 0x1F400, 'kw,heap-keep-out'), (0x21000005, 0x21001008, 'kw,no-dma')], 'lost': 0},
}
IMAGES = ('kern_malloc_list', 'kern_malloc_tlsf', 'smp_demo')
TARGETS = (*IMAGES, *(f'{m}_{e}' for m in ('heap_drv', 'heap_app') for e in ('list', 'tlsf')))


def run(*command, seconds=1500):
    """(exit status, output). At the limit the whole process group ends."""
    with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True) as child:
        try:
            text, _ = child.communicate(timeout=seconds)
        except subprocess.TimeoutExpired:
            os.killpg(child.pid, signal.SIGKILL)
            raise
    return child.returncode, text


class Boards(unittest.TestCase):
    def good(self, *command):
        status, text = run(*command)
        self.assertEqual(status, 0, text[-4000:])
        return text

    def account(self, folder, image, want):
        """The report of the build against the devicetree and against the table in the ELF file. Returns the report."""
        with open(os.path.join(folder, 'heap.json'), encoding='utf-8') as f:
            heap = json.load(f)
        self.assertEqual([(n['base'], n['size']) for n in heap['nodes']], want['ram'])
        parts = [p for n in heap['nodes'] for p in n['parts']]
        for n in heap['nodes']:                                 # no byte twice, none forgotten
                                                                # 중복되거나 빠진 바이트가 없다.
            at = n['base']
            for p in n['parts']:
                self.assertEqual(p['start'], at, p)
                at = p['end']
            self.assertEqual(at, n['base'] + n['size'])
        total = {kind: sum(p['end'] - p['start'] for p in parts if p['kind'] == kind) for kind in ('image', 'heap', 'out', 'lost')}
        self.assertEqual(sum(total.values()), sum(size for _, size in want['ram']))
        self.assertEqual({**total, 'ram': sum(total.values())}, heap['total'])
        self.assertLessEqual(set(want['whole']), {(p['start'], p['end']) for p in parts if p['kind'] == 'heap'})
        self.assertEqual([(p['start'], p['end'], p['what']) for p in parts if p['kind'] == 'out'], want['out'])
        # Lost is what alignment takes: under 8 bytes at each end of a section or a piece.
        # 잃는 공간은 정렬에 드는 양이다. 섹션이나 조각의 양 끝에서 각각 8바이트 미만이다.
        lost = [p for p in parts if p['kind'] == 'lost']
        self.assertTrue(all(p['what'] == 'alignment' and p['end'] - p['start'] < 8 for p in lost), lost)
        self.assertEqual(sum(p['end'] - p['start'] for p in lost if p['start'] >= 0x20010000), want['lost'])
        elf = Elf(os.path.join(folder, image + '.elf'))
        text = next(s for s in elf.sections if s.name == '.rodata')
        at, count = elf.symbol('kw_heap_pieces') - text.addr, elf.symbol('kw_heap_npieces') - text.addr
        rows = [struct.unpack_from('<IIHBB', elf.contents(text), at + 12 * i)
                for i in range(struct.unpack_from('<I', elf.contents(text), count)[0])]
        self.assertEqual([((a + 7) & ~7, b & ~7) for a, b, flags, _, _ in rows if not flags],
                         [(p['start'], p['end']) for p in parts if p['kind'] == 'heap'])
        self.assertEqual([(a, b, FLAGS[flags]) for a, b, flags, _, _ in rows if flags],
                         [o for o in want['out'] if o[2] != 'kw,heap-keep-out'])
        return heap

    def test_boards(self):
        jobs = os.environ.get('CMAKE_BUILD_PARALLEL_LEVEL', '2')
        for board, want in BOARDS.items():
            tree = os.path.join(OUT, board)
            self.good('cmake', '-S', ROOT, '-B', tree, '-G', 'Unix Makefiles', f'-DKW_BOARD={board}', '-DKW_CFG_SYS_HEAP=1',
                      f'-DKW_EXTRA_ROOTS={os.path.join(ROOT, "tests", "target", "heap")}', '-DKW_QEMU_HEAP_ONLY=ON')
            text = self.good('cmake', '--build', tree, '-j', jobs, '--target', *TARGETS)
            with open(os.path.join(tree, 'tests', 'target', 'qemu', 'CMakeFiles', 'kern_malloc_tlsf.normal.dir', 'flags.make'),
                      encoding='utf-8') as f:                   # board.cmake of heap_m3 gives this file an option of its own
                                                                # heap_m3의 board.cmake가 이 파일에 전용 옵션을 준다.
                self.assertEqual(['kw_heap.c.obj_' in line for line in f if '_OPTIONS = ' in line and '-O2' in line], [True])
            for image in IMAGES:
                with self.subTest(board, image=image):
                    heap = self.account(os.path.join(tree, 'images', image), image, want)
                    t = heap['total']
                    line = f'{t["ram"]} bytes of RAM = {t["image"]} image + {t["heap"]} heap + {t["out"]} kept out + {t["lost"]} lost'
                    if f'RAM of {image}:' in text:              # the first build prints it, a tree of --out may be up to date
                                                                # 첫 빌드에서 출력한다. --out의 트리는 이미 최신일 수 있다.
                        self.assertIn(line, text)
                    print(f'{board} {image}: {line}', flush=True)
                    if image == 'smp_demo':
                        continue                                # it never ends
                                                                # 끝나지 않는다.
                    folder = os.path.join(tree, 'images', image)
                    with open(os.path.join(folder, image + '.bin'), 'rb') as f:
                        data = f.read()
                    self.assertFalse(os.fsencode(os.path.realpath(tree)) in data, f'{image} embeds the build directory')
                    engine = image.removeprefix('kern_malloc_')
                    for kind in ('drv', 'app'):
                        self.assertIn(f'heap_{kind}_{engine}.kwm'.encode() + b'\0', data)
                    runner = os.path.join(ROOT, 'tests', 'emu', 'qemu', 'run_qemu.py')
                    out = sum(o[2] != 'kw,heap-keep-out' for o in want['out'])
                    self.good(sys.executable, '-B', runner, 'mps2-an385', os.path.join(folder, image + '.elf'),
                              f'expect=failed_at:0,loaded:4,heap_bytes:{t["heap"]},heap_free:{heap["free_at_start"]},'
                              f'heap_regions:{heap["regions"]},pieces_out:{out},blocks_filled:+')


if __name__ == '__main__':
    if any(not shutil.which(t) for t in ('cmake', 'make', 'arm-none-eabi-gcc', 'qemu-system-arm')):
        print('skipped: needs cmake, make, arm-none-eabi-gcc and qemu-system-arm')
        sys.exit(77)
    if '--out' in sys.argv:
        at = sys.argv.index('--out')
        OUT = os.path.abspath(sys.argv[at + 1])
        del sys.argv[at:at + 2]
        os.makedirs(OUT, exist_ok=True)
        unittest.main()
    with tempfile.TemporaryDirectory(prefix='kwheap-') as OUT:
        unittest.main()

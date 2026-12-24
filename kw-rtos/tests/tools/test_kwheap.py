#!/usr/bin/env python3
"""scripts/kwheap.py: the table of the pieces of RAM that an image leaves, and the account of every byte after the link."""
import json
import re
import unittest

from elfbuild import build
from tooltest import ToolTest

CODE, DATA, MORE = 0x10000000, 0x20000000, 0x20010000


def node(use, base, size, flags=(), core=0, keep_out=()):
    return {'path': f'/memory@{base:x}', 'use': use, 'base': base, 'size': size, 'flags': list(flags), 'core': core,
            'keep_out': [list(k) for k in keep_out]}


BOARD = [node('code_ram', CODE, 0x4000), node('data_ram', DATA, 0x2000), node('', MORE, 0x400)]
SYMBOLS = {'__kw_image_start': CODE, '__kw_image_end': CODE + 0x1004, '__kw_code_free_start': CODE + 0x1008,
           '__kw_code_free_end': CODE + 0x4000, '__kw_data_free_start': DATA + 0x230, '__kw_data_free_end': DATA + 0x2000}


class Heap(ToolTest):
    def given(self, ram):
        return self.write('dt.json', json.dumps({'ram': ram, 'source': 'boards/x/board.dts'}))

    def pieces(self, ram, status=0, text=''):
        self.expect(self.run_tool('kwheap.py', 'pieces', self.given(ram), '-o', self.path('p.c')), status, text)
        with open(self.path('p.c'), encoding='utf-8') as f:
            return f.read()

    def report(self, ram=BOARD, status=0, text='', symbols=(), tlsf=0, sections=()):
        """The report of a small image: 0x1004 bytes of load image, data RAM used up to 0x230 with a hole of 8 bytes."""
        base = [('.kw_boot_share', 8, 3, DATA, DATA, 0x30), ('.kw_hstack', 8, 3, DATA + 0x30, DATA, 0x100),
                ('.data', 1, 3, DATA + 0x130, CODE + 0x1000, bytes(4)), ('.bss', 8, 3, DATA + 0x140, 0, 0xF0),
                ('.text', 1, 6, CODE, CODE, bytes(0x1000))]
        elf = self.write('i.elf', build(base + list(sections),
                                        [(n, v, 0, 0x10, '.text') for n, v in {**SYMBOLS, **dict(symbols)}.items()]))
        config = self.write('c.cmake', f'set(CFG_HEAP_TLSF "{tlsf}")\nset(CFG_HEAP_TLSF_MAX_LOG2 "17")\nset(CFG_HEAP_TLSF_SL_LOG2 "3")\n')
        r = self.run_tool('kwheap.py', 'report', elf, '--json', self.given(ram), '--config', config, '--image', 'demo',
                          '-o', self.path('heap.json'))
        self.expect(r, status, text)
        if status:
            self.assertRaises(OSError, open, self.path('heap.json'))
            return None
        with open(self.path('heap.json'), encoding='utf-8') as f:
            return json.load(f), r.stdout

    def test_table(self):
        text = self.pieces([BOARD[0], node('data_ram', DATA, 0x2000, keep_out=[(0x1000, 0x100), (0x1F00, 0x100)]),
                            node('shared_ram', MORE, 0x400), node('', MORE + 0x1000, 0x20, ['NO_DMA', 'ONE_CORE'], 3)])
        rows = [' '.join(r.split()) for r in re.findall(r'\{ (.*) \},', text)]
        self.assertEqual(rows, [
            '__kw_code_free_start, __kw_code_free_end, 0, 0, 0',
            '__kw_data_free_start, (uint8_t *)0x20001000u, 0, 0, 1',
            '(uint8_t *)0x20001100u, (uint8_t *)0x20001f00u, 0, 0, 1',
            '(uint8_t *)0x20002000u, __kw_data_free_end, 0, 0, 1',
            '__kw_shared_free_start, __kw_shared_free_end, 0, 0, 2',
            '(uint8_t *)0x20011000u, (uint8_t *)0x20011020u, KW_HEAP_PIECE_NO_DMA | KW_HEAP_PIECE_ONE_CORE, 3, 3'])
        self.assertIn('kw_heap_npieces = 6;', text)
        self.pieces([], 2, 'has no memory node')
        self.write('dt.json', '{}')
        self.expect(self.run_tool('kwheap.py', 'pieces', self.path('dt.json'), '-o', self.path('q.c')), 2, 'configure the image again')

    def test_every_byte_has_one_place(self):
        for tlsf in (0, 1):
            result, text = self.report(tlsf=tlsf)
            total = result['total']
            self.assertEqual(total, {'ram': 0x6400, 'image': 0x1004 + 0x30 + 0x100 + 4 + 0xF0, 'heap': 0x2FF8 + 0x1DD0 + 0x400,
                                     'out': 0, 'lost': 4 + 12})
            self.assertEqual(total['ram'], total['image'] + total['heap'] + total['out'] + total['lost'])
            self.assertEqual((result['regions'], result['table']), (3, 488 * tlsf))
            self.assertEqual(result['free_at_start'], total['heap'] - 48 - 488 * tlsf)
            for n in result['nodes']:
                at = n['base']
                for part in n['parts']:
                    self.assertEqual(part['start'], at)
                    at = part['end']
                self.assertEqual(at, n['base'] + n['size'])
            self.assertRegex(text, r'25600 bytes of RAM = 4648 image \+ 20936 heap \+ 0 kept out \+ 16 lost')

    def test_what_stays_out(self):
        ram = [node('code_ram', CODE, 0x4000, ['OFF']), node('data_ram', DATA, 0x2000, keep_out=[(0x1003, 0x100)]),
               node('', MORE, 0x3F), node('', MORE + 0x101, 0x105, ['SLEEP', 'NO_DMA']), node('', MORE + 0x301, 0x105)]
        result, text = self.report(ram)
        self.assertEqual(result['total'], {'ram': 0x4000 + 0x2000 + 0x3F + 0x105 + 0x105, 'image': 0x1228,
                                           'heap': 0x1000 - 0x230 + 0x2000 - 0x1108 + 0x100 - 8 + 0,
                                           'out': 0x2FF8 + 0x100 + 0x105, 'lost': 16 + 3 + 5 + 0x3F + 7 + 6})
        self.assertRegex(text, r'63 +lost: a piece under 64 bytes')
        self.assertRegex(text, r'261 +not in the heap: kw,lost-in-sleep, kw,no-dma')
        self.assertRegex(text, r'256 +not in the heap: kw,heap-keep-out')

    def test_refused(self):
        self.report([BOARD[0], node('data_ram', DATA, 0x2000, keep_out=[(0x200, 0x100)])], 1,
                    'the image reaches 0x2000022f in /memory@20000000, but the memory from 0x20000200 on is kept out')
        off = [node('code_ram', CODE, 0x4000, ['OFF']), node('data_ram', DATA, 0x2000, ['OFF']), node('', MORE, 0x200)]
        self.report(off)
        self.report(off, 1, 'the largest piece of free RAM has 512 bytes, too few', tlsf=1)
        self.report(symbols=[('__kw_data_free_start', DATA + 0x100)], status=2, text='overlaps something else')
        self.report([*BOARD, node('shared_ram', MORE + 0x1000, 0x100)], 2, 'has no symbols for /memory@20011000')
        self.report(sections=[('.odd', 8, 3, MORE + 0x10, MORE, 0x10)], status=2, text='overlaps something else')

    def test_regions_of_tlsf(self):
        """A region above 1 << 17 bytes is cut, the table does not count: as kernel/kw_heap.c does it."""
        big = [BOARD[0], BOARD[1], node('', MORE, 3 * (1 << 17) + 488)]
        self.assertEqual(self.report(big, tlsf=1)[0]['regions'], 5)
        self.assertEqual(self.report(big)[0]['regions'], 3)
        big[2]['size'] += 8
        self.assertEqual(self.report(big, tlsf=1)[0]['regions'], 6)


if __name__ == '__main__':
    unittest.main()

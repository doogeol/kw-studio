#!/usr/bin/env python3
"""kwpl330.py: the listings of four programs, every rule of the layout with a program that breaks it, and programs of the
driver's generator written down again here."""
import random
import unittest

from tooltest import ToolTest

import kwpl330

# A copy of 65,536 bytes; 4,102 bytes from interface 3 in bursts of 4; 16 words to interface 5 one by one; and the longest
# program: interface 31 raises burst requests only, 300 bursts of 8 words and 3 words. tests/drivers/dma/test_pl330.c has the
# driver write the same bytes.
# 65,536바이트 복사, 인터페이스 3에서 4개씩 버스트로 4,102바이트 받기, 인터페이스 5로 한 번에 1워드씩 16워드 보내기, 가장 긴
# 프로그램을 검사한다. 마지막은 인터페이스 31이 버스트 요청만 내며 8워드 버스트 300개와 3워드다.
# tests/drivers/dma/test_pl330.c에서 드라이버가 같은 바이트를 쓰게 한다.
GOLDEN = [('bc0200000000bc0000100080bc0200200080bc01f5417d00200322ff04083c02380613340000', 0, '''\
00: bc 02 00 00 00 00  DMAMOV DAR, 0x00000000
06: bc 00 00 10 00 80  DMAMOV SAR, 0x80001000
0c: bc 02 00 20 00 80  DMAMOV DAR, 0x80002000
12: bc 01 f5 41 7d 00  DMAMOV CCR, 0x007D41F5
18: 20 03              DMALP lc0, 4
1a: 22 ff              DMALP lc1, 256
1c: 04                 DMALD
1d: 08                 DMAST
1e: 3c 02              DMALPEND lc1, back 2
20: 38 06              DMALPEND lc0, back 6
22: 13                 DMAWMB
23: 34 00              DMASEV 0
25: 00                 DMAEND
''', '38 bytes, channel 0, secure, memory to memory: 0x80001000 -> 0x80002000, 1024 x 16 units of 4 bytes = 65536 bytes'),
          ('bc0200000000bc0000100040bc0200300080bc013043cc003518200322ff321827180b133c06380a2000321827180b13'
           '38062001301825180913380613340800', 1, '''\
00: bc 02 00 00 00 00  DMAMOV DAR, 0x00000000
06: bc 00 00 10 00 40  DMAMOV SAR, 0x40001000
0c: bc 02 00 30 00 80  DMAMOV DAR, 0x80003000
12: bc 01 30 43 cc 00  DMAMOV CCR, 0x00CC4330
18: 35 18              DMAFLUSHP 3
1a: 20 03              DMALP lc0, 4
1c: 22 ff              DMALP lc1, 256
1e: 32 18              DMAWFP burst, 3
20: 27 18              DMALDPB 3
22: 0b                 DMASTB
23: 13                 DMAWMB
24: 3c 06              DMALPEND lc1, back 6
26: 38 0a              DMALPEND lc0, back 10
28: 20 00              DMALP lc0, 1
2a: 32 18              DMAWFP burst, 3
2c: 27 18              DMALDPB 3
2e: 0b                 DMASTB
2f: 13                 DMAWMB
30: 38 06              DMALPEND lc0, back 6
32: 20 01              DMALP lc0, 2
34: 30 18              DMAWFP single, 3
36: 25 18              DMALDPS 3
38: 09                 DMASTS
39: 13                 DMAWMB
3a: 38 06              DMALPEND lc0, back 6
3c: 13                 DMAWMB
3d: 34 08              DMASEV 1
3f: 00                 DMAEND
''', '64 bytes, channel 1, non-secure, burst requests of interface 3: 0x40001000 -> 0x80003000, '
           '1025 x 4 units of 1 bytes + 2 units = 4102 bytes'),
          ('bc0200000000bc0000400080bc0200200040bc01050141003528200f302805292813380613341000', 2, '''\
00: bc 02 00 00 00 00  DMAMOV DAR, 0x00000000
06: bc 00 00 40 00 80  DMAMOV SAR, 0x80004000
0c: bc 02 00 20 00 40  DMAMOV DAR, 0x40002000
12: bc 01 05 01 41 00  DMAMOV CCR, 0x00410105
18: 35 28              DMAFLUSHP 5
1a: 20 0f              DMALP lc0, 16
1c: 30 28              DMAWFP single, 5
1e: 05                 DMALDS
1f: 29 28              DMASTPS 5
21: 13                 DMAWMB
22: 38 06              DMALPEND lc0, back 6
24: 13                 DMAWMB
25: 34 10              DMASEV 2
27: 00                 DMAEND
''', '40 bytes, channel 2, secure, single requests of interface 5: 0x80004000 -> 0x40002000, '
           '16 x 1 units of 4 bytes = 64 bytes'),
          ('bc0200000000bc0004100040bc0200500080bc017443dd0035f8200022ff32f827f80b133c06380a202b32f827f80b13'
           '3806bc012443c90032f827f80b13343000', 6, '''\
00: bc 02 00 00 00 00  DMAMOV DAR, 0x00000000
06: bc 00 04 10 00 40  DMAMOV SAR, 0x40001004
0c: bc 02 00 50 00 80  DMAMOV DAR, 0x80005000
12: bc 01 74 43 dd 00  DMAMOV CCR, 0x00DD4374
18: 35 f8              DMAFLUSHP 31
1a: 20 00              DMALP lc0, 1
1c: 22 ff              DMALP lc1, 256
1e: 32 f8              DMAWFP burst, 31
20: 27 f8              DMALDPB 31
22: 0b                 DMASTB
23: 13                 DMAWMB
24: 3c 06              DMALPEND lc1, back 6
26: 38 0a              DMALPEND lc0, back 10
28: 20 2b              DMALP lc0, 44
2a: 32 f8              DMAWFP burst, 31
2c: 27 f8              DMALDPB 31
2e: 0b                 DMASTB
2f: 13                 DMAWMB
30: 38 06              DMALPEND lc0, back 6
32: bc 01 24 43 c9 00  DMAMOV CCR, 0x00C94324
38: 32 f8              DMAWFP burst, 31
3a: 27 f8              DMALDPB 31
3c: 0b                 DMASTB
3d: 13                 DMAWMB
3e: 34 30              DMASEV 6
40: 00                 DMAEND
''', '65 bytes, channel 6, non-secure, burst requests of interface 31: 0x40001004 -> 0x80005000, '
           '300 x 8 units of 4 bytes + 3 units = 9612 bytes')]
COPY, RECEIVE, SEND, LONGEST = (bytes.fromhex(g[0]) for g in GOLDEN)


def mov(rd, value):
    return bytes([0xBC, rd]) + value.to_bytes(4, 'little')


def ccr(units, wl, src, dst, ns):
    return mov(1, (units - 1) << 4 | (units - 1) << 18 | wl << 1 | wl << 15 | src | dst << 14 | 0x400100 | (0x800200 if ns else 0))


def program(way, wl, burst, units, chan=0, port=0, ns=0, burst_only=False, flush=True):
    """What the generator of the driver writes: section "Program" of drivers/dma/pl330.c in another language. way: 'copy',
    'send' or 'receive'."""
    def body(k):
        load, store = ([0x25 | k, port << 3], [0x09 | k]) if way == 'receive' else ([0x05 | k], [0x29 | k, port << 3])
        return bytes([4, 8]) if way == 'copy' else bytes([0x30 | k, port << 3, *load, *store, 0x13])

    def loop(count, b):
        out = b''
        if count >= 256:
            out = bytes([0x20, count // 256 - 1, 0x22, 0xFF]) + b + bytes([0x3C, len(b), 0x38, len(b) + 4])
        return out + (bytes([0x20, count % 256 - 1]) + b + bytes([0x38, len(b)]) if count % 256 else b'')
    k = 2 if burst > 1 or burst_only else 0
    side = way != 'receive', way != 'send'
    out = mov(2, 0) + mov(0, 0x80000000) + mov(2, 0x80100000) + ccr(burst, wl, *side, ns)
    out += bytes([0x35, port << 3]) if way != 'copy' and flush else b''
    out += loop(units // burst, body(k))
    if units % burst and (way == 'copy' or burst_only):
        out += ccr(units % burst, wl, *side, ns) + (body(k) if way == 'copy' else body(k)[:-1])
    elif units % burst:
        out += loop(units % burst, body(0))
    return out + bytes([0x13, 0x34, chan << 3, 0x00])


class TestPl330(ToolTest):
    def test_golden(self):
        for digits, chan, text, summary in GOLDEN:
            r = self.run_tool('kwpl330.py', 'dis', '--hex', digits)
            self.assertEqual((r.returncode, r.stdout), (0, text), r.stderr)
            r = self.run_tool('kwpl330.py', 'check', '--chan', chan, '--hex', digits)
            self.assertEqual((r.returncode, r.stdout), (0, summary + '\n'), r.stderr)

    def test_file(self):
        dump = self.write('prog.bin', COPY + b'\xBC\x07' * 13)          # the rest of the buffer still has older bytes
            # 버퍼의 나머지 부분에는 이전 바이트가 남아 있다.
        r = self.run_tool('kwpl330.py', 'dis', '--base', '0x20000400', dump)
        self.expect(r, 0, '^20000400: bc 02 00 00 00 00 DMAMOV DAR.* 20000425: 00 DMAEND$')
        self.expect(self.run_tool('kwpl330.py', 'check', dump), 0, '^38 bytes, channel 0')

    def test_generated(self):
        """Every shape that the generator has, and its longest programs."""
        rng, seen, longest = random.Random(330), 0, 0
        for i in range(4000):
            way, wl = rng.choice(('copy', 'send', 'receive')), rng.randrange(4)
            burst, only = 1 << rng.randrange(5), way != 'copy' and rng.random() < 0.3
            units = rng.choice((rng.randrange(1, 40), rng.randrange(1, 5000), rng.randrange(1, 65792 * burst)))
            chan, port, ns = rng.randrange(8), rng.randrange(32), rng.randrange(2)
            data = program(way, wl, burst, units, chan, port, ns, only, rng.random() < 0.8)
            text = kwpl330.check(data, 65, chan)
            self.assertTrue(text.startswith('%d bytes, channel %d, ' % (len(data), chan)), text)
            self.assertTrue(text.endswith(' = %d bytes' % (units << wl)), text)
            self.assertEqual(b''.join(raw for _, raw, _ in kwpl330.decode(data)), data)
            seen, longest = seen + 1, max(longest, len(data))
        self.assertEqual((seen, longest), (4000, 65))

    def test_every_byte_counts(self):
        """No byte of a program can change without a message or another summary."""
        for data in (COPY, RECEIVE, SEND, LONGEST):
            summary = kwpl330.check(data)
            for at in range(len(data)):
                for bit in range(8):
                    bad = data[:at] + bytes([data[at] ^ 1 << bit]) + data[at + 1:]
                    try:
                        same = kwpl330.check(bad) == summary
                    except kwpl330.ProgramError:
                        continue
                    self.assertFalse(same, 'byte 0x%02x bit %d' % (at, bit))

    def refused(self, data, text, *more):
        r = self.run_tool('kwpl330.py', 'check', '--hex', data.hex(), *more)
        self.expect(r, 1, text)

    def test_rules(self):
        self.refused(b'\x00', 'DMAMOV DAR, 0 .*expected')
        self.refused(COPY[:2] + b'\x01' + COPY[3:], 'the first DMAMOV must write 0 to DAR')
        self.refused(COPY[:6] + COPY[12:18] + COPY[6:12] + COPY[18:], '06: DMAMOV SAR expected')
        self.refused(mov(2, 0) + mov(0, 1) + mov(2, 2) + mov(1, 0x047D41F5) + COPY[24:], 'cache, instruction, endian swap')
        self.refused(mov(2, 0) + mov(0, 1) + mov(2, 2) + mov(1, 0x007DC1F5) + COPY[24:], 'different units')
        self.refused(mov(2, 0) + mov(0, 1) + mov(2, 2) + mov(1, 0x007941F5) + COPY[24:], 'the bursts of the two sides differ')
        self.refused(mov(2, 0) + mov(0, 1) + mov(2, 2) + mov(1, 0x003D41F5) + COPY[24:], 'privileged')
        self.refused(mov(2, 0) + mov(0, 1) + mov(2, 2) + mov(1, 0x00FD41F5) + COPY[24:], 'one side is secure')
        self.refused(COPY[:24] + b'\x35\x00' + COPY[24:], 'DMAFLUSHP in a copy')
        self.refused(RECEIVE[:25] + b'\x20' + RECEIVE[26:], 'DMAFLUSHP of another interface')
        self.refused(SEND[:18] + ccr(4, 2, 1, 0, 0) + SEND[24:], 'the 16 units of the tail make a whole burst')
        self.refused(COPY[:0x1F] + b'\x03' + COPY[0x20:], 'DMALPEND lc1 back to the body expected')
        self.refused(COPY[:0x21] + b'\x02' + COPY[0x22:], 'DMALPEND lc0 back to DMALP lc1 expected')
        self.refused(SEND[:0x23] + b'\x07' + SEND[0x24:], 'DMALPEND lc0 back to the body expected')
        self.refused(SEND[:0x1B] + b'\xff' + SEND[0x1C:], '256 runs are a nest')
        self.refused(RECEIVE[:0x21] + b'\x20' + RECEIVE[0x22:], 'do not fit the DMAWFP')
        self.refused(SEND[:0x21] + SEND[0x22:], 'DMAWMB expected behind the store')
        self.refused(RECEIVE[:0x33] + b'\x04' + RECEIVE[0x34:], 'the 5 units of the tail make a whole burst')
        self.refused(LONGEST[:0x32] + ccr(8, 2, 0, 1, 1) + LONGEST[0x38:], 'by a shorter burst and nothing else')
        self.refused(LONGEST[:0x32] + ccr(3, 2, 0, 0, 1) + LONGEST[0x38:], 'by a shorter burst and nothing else')
        self.refused(SEND[:18] + ccr(1, 2, 1, 1, 0) + SEND[24:], 'the address of the peripheral advances')
        self.refused(LONGEST[:0x38] + b'\x30\xf8\x25\xf8\x09' + LONGEST[0x3D:], 'in the form of those before expected')
        self.refused(COPY[:24] + COPY[34:], 'DMAWFP single or burst, or DMALD expected')
        self.refused(COPY[:34] + COPY[35:], 'DMAWMB.*expected')
        self.refused(COPY[:35] + COPY[37:], 'DMASEV expected')
        self.refused(COPY, 'DMASEV 0: event n belongs to channel n, and this is channel 3', '--chan', 3)
        self.refused(COPY[:36] + b'\x48\x00', 'DMASEV 9: event n belongs to channel n')
        self.refused(COPY, 'the program has 38 bytes: 37 are the most', '--max', 37)

    def test_decoder(self):
        """The instructions that the driver never uses, and what is none."""
        texts = {'543412': 'DMAADDH SAR, 0x1234', '56ffff': 'DMAADDH DAR, 0xFFFF', '5c0100': 'DMAADNH SAR, 0x0001',
                 '5e0100': 'DMAADNH DAR, 0x0001', '3640': 'DMAWFE 8', '360a': 'DMAWFE 1, invalid', '3108': 'DMAWFP periph, 1',
                 '2c07': 'DMALPEND back 7', '3905': 'DMALPENDS lc0, back 5', '3f05': 'DMALPENDB lc1, back 5', '01': 'DMAKILL',
                 '0c': 'DMASTZ', '12': 'DMARMB', '18': 'DMANOP', 'a20200100020': 'DMAGO C2, 0x20001000, ns',
                 'a00700100020': 'DMAGO C7, 0x20001000', '2b18': 'DMASTPB 3', '07': 'DMALDB'}
        for digits, text in texts.items():
            self.assertEqual([row[2] for row in kwpl330.decode(bytes.fromhex(digits + '00'))], [text, 'DMAEND'], digits)
        known = {bytes.fromhex(d)[0] for d in texts} | {b for g in GOLDEN for _, b, _ in
                                                        ((0, raw[0], 0) for _, raw, _ in kwpl330.decode(bytes.fromhex(g[0])))}
        known |= {0xA2, 0x3B, 0x3D, 0x2B, 0x35}
        for op in range(256):
            try:
                kwpl330.decode(bytes([op, 0, 0, 0, 0, 0, 0]))
                self.assertIn(op, known)
            except kwpl330.ProgramError as e:
                self.assertIn('undefined opcode 0x%02x' % op, str(e))
                self.assertNotIn(op, known)
        for digits, text in (('', '00: the program ends without a DMAEND'), ('18', '01: the program ends without'),
                             ('bc0011', '00: the operand of opcode 0xbc runs past the end'), ('20', 'runs past the end'),
                             ('bc0300000000', 'reserved bits'), ('3409', 'reserved bits'), ('a00800000000', 'reserved bits'),
                             ('ff00', '00: undefined opcode 0xff'), ('2800', 'undefined opcode 0x28')):
            r = self.run_tool('kwpl330.py', 'dis', '--hex', digits)
            self.expect(r, 1, text)

    def test_usage(self):
        for args in ((), ('dis',), ('check', '--hex', 'abc'), ('dis', '--hex', '00', 'file'), ('dis', self.path('none')),
                     ('dis', '--base', 'x', '--hex', '00'), ('check', '--chan', 'x', '--hex', '00'), ('run',)):
            self.expect(self.run_tool('kwpl330.py', *args), 2)
        self.expect(self.run_tool('kwpl330.py', '--help'), 0, 'DMA-330')


if __name__ == '__main__':
    unittest.main()

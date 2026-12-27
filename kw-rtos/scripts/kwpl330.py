#!/usr/bin/env python3
"""kwpl330: takes a program of the Arm DMA-330 (PL330) apart.

  kwpl330.py dis   [--base ADDR] (--hex HEXDIGITS | FILE)
  kwpl330.py check [--max BYTES] [--chan N] (--hex HEXDIGITS | FILE)

FILE    The raw bytes of one program: a dump of prog[n] of struct pl330_data. What lies behind the first DMAEND is ignored.
--hex   The same as two hexadecimal digits per byte, without separators.
dis     One line per instruction: OFFSET: BYTES  MNEMONIC OPERANDS.  With --base, the bus address of the program, addresses
        take the place of the offsets, as CPCn shows them.
check   Has the program the layout that drivers/dma/pl330.c gives to every program?  Prints the first rule that is broken, or
        what the program moves.  --max: its longest length, 65 unless given.  --chan: the channel that it belongs to.

Layout: DMAMOV DAR, 0; DMAMOV SAR; DMAMOV DAR; DMAMOV CCR; for a peripheral DMAFLUSHP, unless its interface cannot; nests of
256 runs of the body; one loop for the other runs; the units behind the last whole burst; DMAWMB, DMASEV of the channel,
DMAEND.  The body for a peripheral ends with DMAWMB, so that a thread that waits for a request has written everything.  Exit status: 0 good, 1 the program is wrong, 2 usage.  Python standard library only."""
import argparse
import sys

PLAIN = {0x00: 'DMAEND', 0x01: 'DMAKILL', 0x04: 'DMALD', 0x05: 'DMALDS', 0x07: 'DMALDB', 0x08: 'DMAST', 0x09: 'DMASTS',
         0x0B: 'DMASTB', 0x0C: 'DMASTZ', 0x12: 'DMARMB', 0x13: 'DMAWMB', 0x18: 'DMANOP'}
# The operand is a number in bits 7:3 of the second byte. DMASTPS and DMASTPB fit the bit pattern of DMALPEND as well.
# 피연산자는 두 번째 바이트의 7:3 비트에 담긴 숫자다. DMASTPS와 DMASTPB도 DMALPEND의 비트 패턴에 맞는다.
NUMBERED = {0x25: 'DMALDPS %d', 0x27: 'DMALDPB %d', 0x29: 'DMASTPS %d', 0x2B: 'DMASTPB %d', 0x30: 'DMAWFP single, %d',
            0x31: 'DMAWFP periph, %d', 0x32: 'DMAWFP burst, %d', 0x34: 'DMASEV %d', 0x35: 'DMAFLUSHP %d'}
LOOP_END = {0x2C: 'DMALPEND', 0x38: 'DMALPEND lc0,', 0x39: 'DMALPENDS lc0,', 0x3B: 'DMALPENDB lc0,', 0x3C: 'DMALPEND lc1,',
            0x3D: 'DMALPENDS lc1,', 0x3F: 'DMALPENDB lc1,'}
ADD = {0x54: 'DMAADDH SAR', 0x56: 'DMAADDH DAR', 0x5C: 'DMAADNH SAR', 0x5E: 'DMAADNH DAR'}
MOVE = {0: 'SAR', 1: 'CCR', 2: 'DAR'}
SAR, CCR, DAR = b'\xbc\x00', b'\xbc\x01', b'\xbc\x02'
MEMORY_BODY = b'\x04\x08'
MOST_BURSTS = 65791                         # 256 nests and 255 runs
                                            # 중첩 256회와 실행 255회


class ProgramError(Exception):
    """The program is wrong: the message says where and why."""


def word(data):
    return int.from_bytes(data, 'little')


def instruction(data, at):
    """(length, text) of the instruction at the offset `at`."""
    op, left = data[at], len(data) - at
    size = 6 if op == 0xBC or op in (0xA0, 0xA2) else 3 if op in ADD else 1 if op in PLAIN else 2
    if not any(op in known for known in (PLAIN, NUMBERED, LOOP_END, ADD, (0x20, 0x22, 0x36, 0xA0, 0xA2, 0xBC))):
        raise ProgramError('%02x: undefined opcode 0x%02x' % (at, op))
    if size > left:
        raise ProgramError('%02x: the operand of opcode 0x%02x runs past the end of the program' % (at, op))
    arg = data[at + 1] if size > 1 else 0
    if op in PLAIN:
        return size, PLAIN[op]
    if op in ADD:
        return size, '%s, 0x%04X' % (ADD[op], word(data[at + 1:at + 3]))
    if op in LOOP_END:
        return size, '%s back %d' % (LOOP_END[op], arg)
    if op in (0x20, 0x22):
        return size, 'DMALP lc%d, %d' % (op >> 1 & 1, arg + 1)
    reserved = arg & ~0x02 & ~0xFF if op == 0xBC else arg & 0x05 if op == 0x36 else arg & 0xF8 if size == 6 else arg & 0x07
    if reserved or (op == 0xBC and arg not in MOVE):
        raise ProgramError('%02x: operand 0x%02x of opcode 0x%02x has reserved bits' % (at, arg, op))
    if op == 0xBC:
        return size, 'DMAMOV %s, 0x%08X' % (MOVE[arg], word(data[at + 2:at + 6]))
    if op == 0x36:
        return size, 'DMAWFE %d%s' % (arg >> 3, ', invalid' if arg & 2 else '')
    if size == 6:
        return size, 'DMAGO C%d, 0x%08X%s' % (arg, word(data[at + 2:at + 6]), ', ns' if op == 0xA2 else '')
    return size, NUMBERED[op] % (arg >> 3)


def decode(data):
    """[(offset, bytes, text)] of a program up to its DMAEND. ProgramError: there is none, or something else in front of it."""
    rows, at = [], 0
    while at < len(data):
        size, text = instruction(data, at)
        rows.append((at, data[at:at + size], text))
        at += size
        if text == 'DMAEND':
            return rows
    raise ProgramError('%02x: the program ends without a DMAEND' % at)


def listing(data, base=None):
    """The lines that dis prints."""
    where = (lambda at: '%02x' % at) if base is None else (lambda at: '%08x' % (base + at & 0xFFFFFFFF))
    return ['%s: %-18s %s' % (where(at), raw.hex(' '), text) for at, raw, text in decode(data)]


class Reader:
    """Walks over the bytes of a program, from one rule of the layout to the next."""

    def __init__(self, data):
        self.data, self.at = data, 0

    def must(self, ok, text):
        if not ok:
            raise ProgramError('%02x: %s' % (self.at, text))

    def ahead(self, *start):
        return any(self.data.startswith(s, self.at) for s in start)

    def take(self, expected, what):
        self.must(self.ahead(expected), '%s expected' % what)
        self.at += len(expected)

    def move(self, start, what):
        self.take(start, 'DMAMOV %s' % what)
        self.at += 4
        return word(self.data[self.at - 4:self.at])


def ccr_fields(r, ccr):
    """(units of a burst, bytes of a unit), and whether each side advances."""
    src, dst = ccr >> 1 & 7, ccr >> 15 & 7
    r.must(ccr & ~0x00FFC3FF == 0, 'CCR 0x%08X: cache, instruction, endian swap or reserved bits are set' % ccr)
    r.must(src == dst and src <= 4, 'CCR 0x%08X: the two sides have different units, or units above 16 bytes' % ccr)
    r.must(ccr >> 4 & 15 == ccr >> 18 & 15, 'CCR 0x%08X: the bursts of the two sides differ' % ccr)
    r.must(ccr >> 8 & 1 and ccr >> 22 & 1, 'CCR 0x%08X: accesses are privileged in every program' % ccr)
    r.must(ccr >> 9 & 1 == ccr >> 23 & 1, 'CCR 0x%08X: one side is secure, the other one not' % ccr)
    return (ccr >> 4 & 15) + 1, 1 << src


def device_body(r):
    """The body of a loop for a peripheral, at the place of the reader: (bytes, interface, 'single' or 'burst')."""
    d = r.data[r.at:r.at + 6]
    r.must(len(d) == 6 and d[0] in (0x30, 0x32), 'DMAWFP single or burst, or DMALD expected')
    k, p3 = d[0] & 2, d[1]
    receive = bytes([0x30 | k, p3, 0x25 | k, p3, 0x09 | k])
    send = bytes([0x30 | k, p3, 0x05 | k, 0x29 | k, p3])
    r.must(d[:5] in (receive, send), 'the load and the store do not fit the DMAWFP in front of them')
    r.must(d[5] == 0x13, 'DMAWMB expected behind the store: a stop would not know what is written')
    return d, p3 >> 3, 'burst' if k else 'single'


def loops(r, body):
    """Nests of 256 runs, then a loop for the rest. The number of runs of the body."""
    runs, n = 0, len(body)
    if r.data[r.at:r.at + 1] == b'\x20' and r.data[r.at + 2:r.at + 4] == b'\x22\xff':
        runs = 256 * (r.data[r.at + 1] + 1)
        r.at += 4
        r.take(body, 'the body of the loop')
        r.take(bytes([0x3C, n]), 'DMALPEND lc1 back to the body')
        r.take(bytes([0x38, n + 4]), 'DMALPEND lc0 back to DMALP lc1')
    if r.ahead(b'\x20') and r.data.startswith(body, r.at + 2):
        r.must(r.data[r.at + 1] < 255, '256 runs are a nest, not a loop')
        runs += r.data[r.at + 1] + 1
        r.at += 2 + n
        r.take(bytes([0x38, n]), 'DMALPEND lc0 back to the body')
    return runs


def check(data, longest=65, chan=None):
    """What the program does, as text. ProgramError: the first rule of the layout that it breaks."""
    r = Reader(data)
    decode(data)                                                # nothing but instructions, up to a DMAEND
                                                                # DMAEND까지 명령만 있어야 한다.
    r.must(r.move(DAR, 'DAR, 0 (erratum 619517)') == 0, 'the first DMAMOV must write 0 to DAR (erratum 619517)')
    src, dst = r.move(SAR, 'SAR'), r.move(DAR, 'DAR')
    ccr = r.move(CCR, 'CCR')
    burst, width = ccr_fields(r, ccr)
    flushed = r.data[r.at + 1] >> 3 if r.ahead(b'\x35') else None
    r.at += 2 if flushed is not None else 0
    look = Reader(data)                                         # at the first body: behind the start of a loop or the CCR of a tail
                                                                # 첫 본문 위치다. 루프 시작 명령이나 나머지 처리용 CCR 바로 뒤다.
    nest = r.data[r.at + 2:r.at + 4] == b'\x22\xff'
    look.at = r.at + (6 if r.ahead(CCR) else 0 if not r.ahead(b'\x20') else 4 if nest else 2)
    if look.ahead(MEMORY_BODY):
        body, port, form = MEMORY_BODY, None, 'burst'
        r.must(flushed is None, 'DMAFLUSHP in a copy between memories')
    else:
        body, port, form = device_body(look)
        r.must(flushed in (None, port), 'DMAFLUSHP of another interface than that of the DMAWFP')
        r.must(ccr & (1 if body[4] in (0x09, 0x0B) else 1 << 14) == 0, 'the address of the peripheral advances')
    # Single requests always move one unit: behind a CCR with a longer burst they are the tail, and there is no whole burst.
    # 단일 요청은 언제나 한 단위씩 옮긴다. 더 긴 버스트를 지정한 CCR 뒤에 오면 나머지 처리용이고 완전한 버스트는 없다.
    runs, tail = loops(r, body) if form == 'burst' or burst == 1 else 0, 0
    if r.ahead(CCR):                                            # one shorter burst
                                                                # 짧은 버스트 한 번
        last = r.move(CCR, 'CCR')
        tail = (last >> 4 & 15) + 1
        r.must((last ^ ccr) & ~0x003C00F0 == 0 and ccr_fields(r, last)[0] < burst, 'the last CCR 0x%08X must differ from '
               'the first one, 0x%08X, by a shorter burst and nothing else' % (last, ccr))
        r.must(form == 'burst', 'a shorter burst behind single requests')
        r.take(body if port is None else body[:-1], 'one load and one store in the form of those before')
    elif port is not None and r.ahead(b'\x20'):                 # single requests behind bursts
                                                                # 버스트 뒤의 단일 요청
        at = r.at
        r.at += 2
        last = device_body(r)
        r.at = at
        r.must(last[1:] == (port, 'single') and burst > 1, 'a second loop that is no tail of single requests')
        tail = loops(r, last[0])
        r.must(tail < burst, 'the %d units of the tail make a whole burst' % tail)
    r.must(runs + tail != 0 and runs <= MOST_BURSTS, '%d bursts: 1 to %d are possible' % (runs, MOST_BURSTS))
    r.take(b'\x13', 'DMAWMB: the event must not come before the last write')
    r.must(r.ahead(b'\x34'), 'DMASEV expected')
    event = r.data[r.at + 1] >> 3
    r.must(event == chan if chan is not None else event < 8, 'DMASEV %d: event n belongs to channel n%s' %
           (event, '' if chan is None else ', and this is channel %d' % chan))
    r.at += 2
    r.take(b'\x00', 'DMAEND')
    r.must(r.at <= longest, 'the program has %d bytes: %d are the most' % (r.at, longest))
    way = 'memory to memory' if port is None else '%s requests of interface %d' % (form, port)
    fixed = [' (fixed)' if port is None and not ccr >> bit & 1 else '' for bit in (0, 14)]
    if port is not None:                                        # the other side is the peripheral
                                                                # 반대쪽은 주변장치다.
        fixed = [' (fixed)' if body[4] not in (0x09, 0x0B) and not ccr & 1 else '',
                 ' (fixed)' if body[4] in (0x09, 0x0B) and not ccr >> 14 & 1 else '']
    return '%d bytes, channel %d, %s, %s: 0x%08X%s -> 0x%08X%s, %d x %d units of %d bytes%s = %d bytes' % (
        r.at, event, 'non-secure' if ccr >> 9 & 1 else 'secure', way, src, fixed[0], dst, fixed[1], runs, burst, width,
        ' + %d units' % tail if tail else '', (runs * burst + tail) * width)


def number(text):
    return int(text, 0)


def main():
    parser = argparse.ArgumentParser(prog='kwpl330.py', description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='command', required=True)
    for name in ('dis', 'check'):
        p = sub.add_parser(name)
        p.add_argument('file', nargs='?', metavar='FILE')
        p.add_argument('--hex', metavar='HEXDIGITS')
        if name == 'dis':
            p.add_argument('--base', type=number, metavar='ADDR')
        else:
            p.add_argument('--max', type=number, default=65, metavar='BYTES')
            p.add_argument('--chan', type=number, metavar='N')
    a = parser.parse_args()
    if (a.file is None) == (a.hex is None):
        parser.error('a FILE or --hex HEXDIGITS')
    try:
        if a.hex is not None:
            data = bytes.fromhex(a.hex)
        else:
            with open(a.file, 'rb') as f:
                data = f.read()
    except (OSError, ValueError) as e:
        print('kwpl330.py: %s' % e, file=sys.stderr)
        return 2
    try:
        print('\n'.join(listing(data, a.base)) if a.command == 'dis' else check(data, a.max, a.chan))
    except ProgramError as e:
        print('kwpl330.py: %s' % e, file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())

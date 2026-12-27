#!/usr/bin/env python3
"""Packs, lists and checks images of BL1, the second boot stage (Python standard library only).

  bl1img.py pack bl1.elf -o bl1.img [@ARGFILE] --version N --cpu KIND --id CHIP:BOARD [--id ...]
            --code-ram BASE:SIZE --loader-size N [--data-ram BASE:SIZE] [--min-rom N] [--rollback N]
            [--stamp N] [--state new|confirmed] [--sig FILE]
  bl1img.py pack --raw bl1.bin --load ADDR -o bl1.img ...
  bl1img.py info bl1.img
  bl1img.py verify bl1.img --chip ID [--board ID] [--rom N] [--code-ram BASE:SIZE] [--accept KIND ...]

An image file is what a slot holds from its first byte (boot contract 1.0, section 2):

  0x0000  header, 128 bytes, then 0xFF
  0x0200  state record: words that say "confirmed", "on trial", "tried"; 0xFF = none
  0x1000  payload, padded with 0 to a multiple of 512; then the signature block, if any, padded the same way

The same file goes into slot 1 and slot 2. The CRCs prove integrity, not origin: nothing here is a signature.
Exit status: 0 done, 1 image refused, 2 wrong command line.
"""
import argparse
import struct
import sys
import zlib

MAGIC = 0x474D494B
TYPE_BL1, TYPE_FW = 1, 2
SLOT_SIZE = {TYPE_BL1: 0x10000, TYPE_FW: 0x70000}
PAYLOAD_OFF = 0x1000
MAX_PAYLOAD = SLOT_SIZE[TYPE_BL1] - PAYLOAD_OFF         # payload and signature block of a BL1 together
                                                        # BL1 하나의 페이로드와 서명 블록을 합친 크기
MAX_SIG = 4096
K_CONFIRM, K_TRIAL, K_TRIED = 0x4B4F4B4F, 0x4C495254, 0x44495254
STATE_KEYS = (K_CONFIRM, K_TRIAL, K_TRIED)
OFF_CONFIRM, OFF_TRIAL, OFF_TRIED = 0, 16, (32, 48, 64, 80)     # inside the state block
                                                                # 상태 블록 안
HEADER = struct.Struct('<I4B2H6I2H2I')                  # up to and with payload_crc; ids, reserved and hdr_crc follow
                                                        # payload_crc까지 포함한다. 뒤에 ids, reserved, hdr_crc가 이어진다.
FIELDS = ('magic', 'hdr_version', 'type', 'cpu', 'n_ids', 'flags_opt', 'flags_req', 'payload_size', 'load_addr',
          'entry', 'version', 'rollback', 'min_bl1', 'min_rom', 'sig_size', 'stamp', 'payload_crc')
CPU_KINDS = {0x01: 'Cortex-M0', 0x02: 'Cortex-M0+', 0x03: 'Cortex-M3', 0x04: 'Cortex-M4', 0x05: 'Cortex-M4 FPv4-SP',
             0x06: 'Cortex-M7', 0x07: 'Cortex-M7 FPv5-SP', 0x08: 'Cortex-M7 FPv5-DP', 0x10: 'RV32IMC'}
RISCV_KINDS = (0x10,)
EM_ARM, EM_RISCV = 40, 243
REJECT = {0x10: 'header block cannot be read', 0x11: 'magic', 0x12: 'header version', 0x13: 'header CRC',
          0x14: 'type', 0x15: 'unknown required flag', 0x16: 'CPU kind', 0x17: 'identity', 0x18: 'range',
          0x19: 'needs a newer ROM', 0x1A: 'needs a BL1', 0x20: 'payload cannot be read', 0x21: 'payload CRC'}


class ImageError(Exception):
    """The input cannot become, or is not, a valid image."""


def rnd(n):
    return (n + 511) & ~511


def crc32(data):
    return zlib.crc32(data) & 0xFFFFFFFF


class Elf:
    """The parts of a 32-bit little-endian ELF file that the tools of BL1 need."""

    def __init__(self, data):
        try:
            self._parse(data)
        except (struct.error, IndexError, ValueError) as e:
            raise ImageError('damaged ELF file: %s' % e)

    def _parse(self, data):
        if data[:6] != b'\x7fELF\x01\x01':
            raise ImageError('not a 32-bit little-endian ELF file')
        self.data = data
        self.machine, = struct.unpack_from('<H', data, 18)
        phoff, shoff = struct.unpack_from('<2I', data, 28)
        phsize, phnum, shsize, shnum, shstr = struct.unpack_from('<5H', data, 42)
        self.segments = []          # loadable: (paddr, file bytes, size in memory)
                                    # 적재할 수 있는 항목은 (paddr, 파일 바이트, 메모리 크기)다.
        for i in range(phnum):
            kind, off, _, paddr, filesz, memsz = struct.unpack_from('<6I', data, phoff + i * phsize)
            if kind == 1:
                if filesz and off + filesz > len(data):     # .bss has no bytes, and its offset may be anywhere
                                                            # .bss에는 파일 바이트가 없으므로 오프셋은 어디든 될 수 있다.
                    raise ValueError('segment %d lies outside the file' % i)
                self.segments.append((paddr, data[off:off + filesz], memsz))
        raw = [struct.unpack_from('<10I', data, shoff + i * shsize) for i in range(shnum)]
        self.sections = []          # (name, type, flags, address, bytes)
                                    # (이름, 타입, 플래그, 주소, 바이트)
        for s in raw:
            body = b'' if s[1] == 8 else data[s[4]:s[4] + s[5]]
            self.sections.append((self._str(raw[shstr], s[0]), s[1], s[2], s[3], body))
        self.symbols = []           # (name, value, section index)
                                    # (이름, 값, 섹션 인덱스)
        self.offered = []           # names this file defines for others: global or weak
                                    # 다른 파일을 위해 이 파일이 정의한 전역 또는 약한 심벌 이름
        for s in raw:
            if s[1] == 2:
                for o in range(s[4], s[4] + s[5], 16):
                    name, value, _, info, _, shndx = struct.unpack_from('<3I2BH', data, o)
                    self.symbols.append((self._str(raw[s[6]], name), value, shndx))
                    if info >> 4 and shndx:
                        self.offered.append(self.symbols[-1][0])

    def _str(self, table, off):
        start = table[4] + off
        return self.data[start:self.data.index(b'\0', start)].decode('ascii', 'replace')

    def symbol(self, name):
        for n, value, shndx in self.symbols:
            if n == name and shndx:
                return value
        raise ImageError('no symbol %s in the ELF file' % name)


def elf_payload(elf):
    """(load address, bytes): from the lowest to the highest byte that has file content, gaps filled with 0."""
    parts = [(addr, body) for addr, body, _ in elf.segments if body]     # .bss and stack are no part of the image
        # .bss와 스택은 이미지에 포함되지 않는다.
    if not parts:
        raise ImageError('the ELF file has no loadable content')
    low = min(a for a, _ in parts)
    high = max(a + len(b) for a, b in parts)
    if high - low > MAX_PAYLOAD:
        raise ImageError('content from 0x%08X to 0x%08X: %d bytes, more than the %d of a slot'
                         % (low, high, high - low, MAX_PAYLOAD))
    out = bytearray(high - low)
    for addr, body in parts:
        out[addr - low:addr - low + len(body)] = body
    return low, bytes(out)


def check_layout(payload, load, entry, cpu, sig, code_ram, loader_size, data_ram):
    """Refuses what a ROM would refuse and what cannot run."""
    size = len(payload)
    end = code_ram[0] + code_ram[1]
    if not 8 <= size <= MAX_PAYLOAD:
        raise ImageError('payload of %d bytes: it has to be 8..%d' % (size, MAX_PAYLOAD))
    if load < end - loader_size or load + size > end:
        raise ImageError('payload 0x%08X..0x%08X lies outside the loader area 0x%08X..0x%08X'
                         % (load, load + size, end - loader_size, end))
    if load % 4:
        raise ImageError('load address 0x%08X is not a multiple of 4' % load)
    if len(sig) > MAX_SIG:
        raise ImageError('signature block of %d bytes, at most %d' % (len(sig), MAX_SIG))
    if sig and (len(sig) < 4 or sig[:2] == b'\0\0'):
        raise ImageError('the signature block does not begin with a scheme (not 0) and a length')
    total = rnd(size) + rnd(len(sig))
    if total > MAX_PAYLOAD:
        raise ImageError('payload and signature block take %d bytes, more than the %d of a slot' % (total, MAX_PAYLOAD))
    if load + total > end:
        raise ImageError('whole blocks up to 0x%08X pass the end of code RAM 0x%08X: the ROM refuses the image (0x18)'
                         % (load + total, end))
    if entry % 4 or not load <= entry <= load + size - 8:
        raise ImageError('entry 0x%08X: not a multiple of 4 inside the payload' % entry)
    if cpu not in RISCV_KINDS:
        sp, pc = struct.unpack_from('<2I', payload, entry - load)
        if not pc & 1 or not load <= pc - 1 < load + size:
            raise ImageError('word 1 of the vector table, 0x%08X, is no Thumb address inside the payload' % pc)
        if data_ram and not data_ram[0] < sp <= data_ram[0] + data_ram[1]:
            raise ImageError('word 0 of the vector table, 0x%08X, is no stack pointer in data RAM' % sp)


def make_header(fields, ids):
    body = HEADER.pack(*(fields[f] for f in FIELDS))
    body += b''.join(struct.pack('<2H', *i) for i in ids)
    body = body.ljust(124, b'\0')
    return body + struct.pack('<I', crc32(body))


def build(payload, load, entry, cpu, version, ids, rollback=0, min_rom=0, stamp=0, sig=b'', confirmed=False):
    """(image file, stamp that was used)."""
    if not 1 <= len(ids) <= 8:
        raise ImageError('%d identities: a header holds 1..8' % len(ids))
    for chip, _ in ids:
        if chip in (0, 0xFFFF):
            raise ImageError('chip id 0x%04X is never used' % chip)
    f = dict(magic=MAGIC, hdr_version=1, type=TYPE_BL1, cpu=cpu, n_ids=len(ids), flags_opt=0, flags_req=0,
             payload_size=len(payload), load_addr=load, entry=entry, version=version, rollback=rollback, min_bl1=0,
             min_rom=min_rom, sig_size=len(sig), stamp=stamp, payload_crc=crc32(payload))
    while True:         # a state word must never look like erased or cleared storage (contract 2.5)
                        # 상태 워드는 저장장치를 지우거나 0으로 비운 값과 절대 같아서는 안 된다(규약 2.5).
        header = make_header(f, ids)
        hdr_crc, = struct.unpack_from('<I', header, 124)
        if all(hdr_crc ^ k not in (0, 0xFFFFFFFF) for k in STATE_KEYS):
            break
        f['stamp'] = (f['stamp'] + 1) & 0xFFFFFFFF
    head = bytearray(b'\xff' * PAYLOAD_OFF)
    head[0:128] = header
    if confirmed:
        struct.pack_into('<I', head, 0x200 + OFF_CONFIRM, hdr_crc ^ K_CONFIRM)
    body = payload.ljust(rnd(len(payload)), b'\0') + sig.ljust(rnd(len(sig)), b'\0')
    return bytes(head) + body, f['stamp']


def parse(img):
    """The header of an image as a dictionary, whatever its fields say."""
    if len(img) < 0x400:
        raise ImageError('%d bytes: shorter than the header and the state block' % len(img))
    h = dict(zip(FIELDS, HEADER.unpack_from(img, 0)))
    h['ids'] = [struct.unpack_from('<2H', img, 48 + 4 * i) for i in range(8)]
    h['hdr_crc'], = struct.unpack_from('<I', img, 124)
    return h


def state(img, hdr_crc):
    """(confirmed, trial, number of tried words that are set) of the state record."""
    def is_set(off, key):
        return struct.unpack_from('<I', img, 0x200 + off)[0] == hdr_crc ^ key
    return is_set(OFF_CONFIRM, K_CONFIRM), is_set(OFF_TRIAL, K_TRIAL), sum(is_set(o, K_TRIED) for o in OFF_TRIED)


def verify(img, chip, board=0, rom=None, code_ram=None, accept=None, types=(TYPE_BL1,)):
    """The checks of a ROM in the order of contract 2.3: (reject code or 0, text). What only the chip knows and the
    caller does not give (ROM version, code RAM, accepted CPU kinds) is not checked; board 0 = unknown."""
    try:
        h = parse(img)
    except ImageError as e:
        return 0x10, str(e)
    if h['magic'] != MAGIC:
        return 0x11, '0x%08X' % h['magic']
    if h['hdr_version'] != 1:
        return 0x12, '%d' % h['hdr_version']
    if crc32(img[:124]) != h['hdr_crc']:
        return 0x13, 'computed %08X, stored %08X' % (crc32(img[:124]), h['hdr_crc'])
    if h['type'] not in types:
        return 0x14, '%d' % h['type']
    if h['flags_req']:
        return 0x15, '0x%04X' % h['flags_req']
    if accept is not None and h['cpu'] not in accept:
        return 0x16, '0x%02X' % h['cpu']
    if not any(c == chip and (b == 0 or board == 0 or b == board) for c, b in h['ids'][:min(h['n_ids'], 8)]):
        return 0x17, 'no entry for chip 0x%04X, board 0x%04X' % (chip, board)
    room = SLOT_SIZE.get(h['type'], 0) - PAYLOAD_OFF
    size, load = h['payload_size'], h['load_addr']
    total = rnd(size) + rnd(h['sig_size'])
    if not 8 <= size <= room or h['sig_size'] > MAX_SIG or total > room:
        return 0x18, 'payload %d, signature block %d' % (size, h['sig_size'])
    if load % 4 or load + total > 1 << 32:
        return 0x18, 'load address 0x%08X' % load
    if code_ram and not (code_ram[0] <= load and load + total <= code_ram[0] + code_ram[1]):
        return 0x18, '0x%08X..0x%08X is not inside code RAM' % (load, load + total)
    if h['entry'] % 4 or not load <= h['entry'] <= load + size - 8:
        return 0x18, 'entry 0x%08X' % h['entry']
    if rom is not None and h['min_rom'] > rom:
        return 0x19, 'ROM %d, needed %d' % (rom, h['min_rom'])
    if h['type'] == TYPE_FW and h['min_bl1']:
        return 0x1A, 'BL1 %d' % h['min_bl1']
    if len(img) < PAYLOAD_OFF + total:
        return 0x20, 'file of %d bytes, needed %d' % (len(img), PAYLOAD_OFF + total)
    crc = crc32(img[PAYLOAD_OFF:PAYLOAD_OFF + size])
    if crc != h['payload_crc']:
        return 0x21, 'computed %08X, stored %08X' % (crc, h['payload_crc'])
    return 0, 'version %d, %s' % (h['version'], 'confirmed' if state(img, h['hdr_crc'])[0] else 'not confirmed')


def number(text, bits=32):
    try:
        n = int(text.rstrip('uUlL'), 0)
    except ValueError:
        raise argparse.ArgumentTypeError('"%s" is no number' % text)
    if not 0 <= n < 1 << bits:
        raise argparse.ArgumentTypeError('%s does not fit into %d bits' % (text, bits))
    return n


def half(text):
    return number(text, 16)


def pair(text, bits=32):
    parts = text.split(':')
    if len(parts) != 2:
        raise argparse.ArgumentTypeError('"%s": two numbers separated by ":" expected' % text)
    return number(parts[0], bits), number(parts[1], bits)


def identity(text):
    return pair(text, 16)


def cpu_kind(text):
    n = number(text, 8)
    if n not in CPU_KINDS:
        raise argparse.ArgumentTypeError('%s is no CPU kind of the contract (9.1)' % text)
    return n


class Parser(argparse.ArgumentParser):
    def convert_arg_line_to_args(self, line):
        """An argument file is scripts/imgargs.in after the preprocessor: one option with its value per line, perhaps
        blanks around ":". Other lines are what the headers of chip and board left behind."""
        words = line.replace(':', ' : ').split()
        if not words or not words[0].startswith('--'):
            return []
        return [words[0], ''.join(words[1:])] if len(words) > 1 else words


def read(path):
    with open(path, 'rb') as f:
        return f.read()


def cmd_pack(a):
    if (a.elf is None) == (a.raw is None):
        raise ImageError('give one input: an ELF file or --raw')
    if a.raw is not None:
        if a.load is None:
            raise ImageError('--raw needs --load')
        load, payload = a.load, read(a.raw)
        entry = load                    # the vector table or the first instruction is the first thing of the image
                                        # 이미지의 맨 앞에는 벡터 테이블 또는 첫 명령어가 온다.
    else:
        elf = Elf(read(a.elf))
        riscv = a.cpu in RISCV_KINDS
        if elf.machine != (EM_RISCV if riscv else EM_ARM):
            raise ImageError('ELF machine %d does not fit CPU kind 0x%02X (%s)' % (elf.machine, a.cpu, CPU_KINDS[a.cpu]))
        load, payload = elf_payload(elf)
        entry = elf.symbol('bl1_reset' if riscv else 'bl1_vectors')
    sig = read(a.sig) if a.sig else b''
    check_layout(payload, load, entry, a.cpu, sig, a.code_ram, a.loader_size, a.data_ram)
    img, stamp = build(payload, load, entry, a.cpu, a.version, a.id, a.rollback, a.min_rom, a.stamp, sig,
                       a.state == 'confirmed')
    if stamp != a.stamp:
        print('stamp %d gives a header CRC that the state record cannot use: stamp %d taken' % (a.stamp, stamp))
    with open(a.output, 'wb') as f:
        f.write(img)
    print('%s: version %d, payload %d bytes at 0x%08X, file %d bytes' % (a.output, a.version, len(payload), load, len(img)))
    return 0


def cmd_info(a):
    img = read(a.image)
    h = parse(img)
    for name in FIELDS[:-1]:
        note = ''
        if name == 'cpu':
            note = '  ' + CPU_KINDS.get(h['cpu'], 'unknown')
        elif name == 'type':
            note = '  ' + {TYPE_BL1: 'BL1', TYPE_FW: 'firmware'}.get(h['type'], 'unknown')
        print('%-13s 0x%X (%d)%s' % (name, h[name], h[name], note))
    for i in range(min(h['n_ids'], 8)):
        print('%-13s chip 0x%04X, board 0x%04X%s' % (('ids[%d]' % i,) + h['ids'][i] + ('' if h['ids'][i][1] else ' (every board)',)))
    end = PAYLOAD_OFF + h['payload_size']
    for name, stored, crc in (('payload_crc', h['payload_crc'], crc32(img[PAYLOAD_OFF:end]) if end <= len(img) else None),
                              ('hdr_crc', h['hdr_crc'], crc32(img[:124]))):
        print('%-13s %08X  %s' % (name, stored, 'payload is not complete' if crc is None else
                                  'right' if crc == stored else 'WRONG, computed %08X' % crc))
    confirmed, trial, tried = state(img, h['hdr_crc'])
    print('%-13s confirm %s, trial %s, tried %d of %d' % ('state', 'set' if confirmed else 'not set',
                                                          'set' if trial else 'not set', tried, len(OFF_TRIED)))
    return 0


def cmd_verify(a):
    code, text = verify(read(a.image), a.chip, a.board, a.rom, a.code_ram, a.accept)
    print('0x%02X %s: %s' % (code, REJECT.get(code, 'usable'), text))
    return 1 if code else 0


def main(argv=None):
    p = Parser(prog='bl1img.py', description='Packs, lists and checks images of BL1.', fromfile_prefix_chars='@')
    sub = p.add_subparsers(dest='command', required=True, parser_class=argparse.ArgumentParser)
    s = sub.add_parser('pack', help='make an image file; @FILE reads arguments from a file')
    s.add_argument('elf', nargs='?', help='linked BL1')
    s.add_argument('--raw', metavar='FILE', help='a memory image instead of an ELF file; its entry is its first byte')
    s.add_argument('--load', type=number, metavar='ADDR', help='load address of --raw')
    s.add_argument('-o', '--output', required=True)
    s.add_argument('--version', type=number, required=True)
    s.add_argument('--cpu', type=cpu_kind, required=True, help='CPU kind (contract 9.1)')
    s.add_argument('--id', type=identity, action='append', required=True, metavar='CHIP:BOARD', help='board 0 = every board')
    s.add_argument('--code-ram', type=pair, required=True, metavar='BASE:SIZE')
    s.add_argument('--loader-size', type=number, required=True, help='size of the loader area at the end of code RAM')
    s.add_argument('--data-ram', type=pair, metavar='BASE:SIZE')
    s.add_argument('--min-rom', type=half, default=0)
    s.add_argument('--rollback', type=number, default=0)
    s.add_argument('--stamp', type=number, default=0)
    s.add_argument('--state', choices=('new', 'confirmed'), default='new')
    s.add_argument('--sig', metavar='FILE', help='signature block: scheme, length, data')
    s.set_defaults(run=cmd_pack)
    s = sub.add_parser('info', help='print the header and the state record')
    s.add_argument('image')
    s.set_defaults(run=cmd_info)
    s = sub.add_parser('verify', help='the checks of a ROM; prints the reject code')
    s.add_argument('image')
    s.add_argument('--chip', type=half, required=True)
    s.add_argument('--board', type=half, default=0, help='0 = unknown')
    s.add_argument('--rom', type=half, help='ROM version; not checked without')
    s.add_argument('--code-ram', type=pair, metavar='BASE:SIZE', help='the load window; not checked without')
    s.add_argument('--accept', type=cpu_kind, action='append', metavar='KIND', help='CPU kinds of the chip; not checked without')
    s.set_defaults(run=cmd_verify)
    a = p.parse_args(argv)
    try:
        return a.run(a)
    except (ImageError, OSError) as e:
        print('bl1img.py: %s' % e, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())

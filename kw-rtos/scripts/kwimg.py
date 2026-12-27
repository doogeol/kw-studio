#!/usr/bin/env python3
"""kwimg: the image file of a firmware: what a loader starts, a factory writes and the updater installs.

  kwimg.py pack FIRMWARE.elf -o FILE.img --version N --cpu KIND --id CHIP:BOARD [--id CHIP:BOARD]...
                --code-ram BASE:SIZE --loader-size N [--data-ram BASE:SIZE] [--min-bl1 N] [--min-rom N] [--rollback N]
                [--stamp N] [--state new|trial|confirmed] [--direct] [--sig-size N] [--sig FILE] [--to-sign FILE]
  kwimg.py pack --raw PAYLOAD.bin --load ADDR [--entry ADDR] -o FILE.img ...      a payload without ELF file
  kwimg.py info FILE.img
  kwimg.py verify FILE.img --chip ID [--board ID] [--bl1 VERSION] [--rom VERSION] [--accept KIND]...
                [--code-ram BASE:SIZE --loader-size N] [--floor N]
  kwimg.py medium --layout 1|2|3 -o OUT [--slot 3=FILE.img] [--slot 4=FILE.img]
  kwimg.py send PORT FILE.img bl1|fw [--downgrade] [--force] [--baud N]

pack    The payload is what the ELF file stores in its loadable segments, from the lowest to the highest load address.
        --id names a chip and a board of it that the image may run on, board 0: every board of the chip.  --direct: the
        image may reach into the last --loader-size bytes of code RAM, and then only the ROM can load it.
        Signing takes two calls with the same arguments: --sig-size N --to-sign FILE writes the bytes that a signature
        covers and an image whose signature block is empty; --sig FILE puts the finished block in.
verify  Would a loader start the image?  --bl1: the loader is a BL1 of that version, --rom alone: the ROM itself.  What
        cannot be checked without an option that is missing is listed.
medium  Files for the production line, for firmware slots only: 1 eMMC boot areas (OUT.boot1, OUT.boot2), 2 eMMC user
        area, 3 SPI NOR.  Each file begins at the first slot that is named; the address to write it to is printed.

send    Installs the file through the shell of a running firmware, over a serial line: the command "update put", whose two
        prompts it waits for.  "update trial" starts the image, and should come at once: behind a BL1 the next reset of
        any cause tries a firmware, too, without a watchdog (doc/boot.md).  PORT is a terminal device, 8N1 without flow
        control, and nobody else may read from it meanwhile.  Not on Windows.

The format is that of the boot contract 1.0 (boot-contract.md in the documents of the repository), sections 2 and 3.
Numbers are decimal or 0x...  The same input gives the same bytes.  Exit status: 0 ok, 1 refused or not usable, 2 bad
input.  Python standard library only.  verify(), slot_state() and upload() are functions for other tools, too.
"""
import argparse
import collections
import os
import re
import struct
import sys
import time
import zlib

from kwelf import EM_ARM, PT_LOAD, Elf, ElfError, remove_report
from kwmod import KINDS                     # the CPU kinds: name -> (number, machine, ..., build attributes)
                                            # CPU 종류별 이름과 (번호, 머신, ..., 빌드 속성)의 대응 관계

MAGIC, HEADER_VERSION, FIRMWARE = 0x474D494B, 1, 2
TYPES = {1: 'BL1', FIRMWARE: 'firmware'}
BLOCK, STATE_AT, PAYLOAD_AT = 512, 0x200, 0x1000
SLOT_SIZE = 0x70000                         # of a firmware slot
                                            # 펌웨어 slot의 정보
ROOM = SLOT_SIZE - PAYLOAD_AT               # payload and signature block, each rounded up to whole blocks
                                            # 페이로드와 서명 블록의 크기를 각각 블록 단위로 올림한다.
MAX_SIGNATURE = 4096
# magic, hdr_version, type, cpu, n_ids, flags_opt, flags_req, payload_size, load_addr, entry, version, rollback, min_bl1,
# min_rom, sig_size, stamp, payload_crc, ids[8], reserved, hdr_crc
# 필드 순서는 magic, hdr_version, type, cpu, n_ids, flags_opt, flags_req, payload_size, load_addr, entry, version, rollback,
# min_bl1, min_rom, sig_size, stamp, payload_crc, ids[8], reserved, hdr_crc다.
HEADER = struct.Struct('<I4B2H6I2H2I16H44xI')
FIELDS = ('magic hdr_version type cpu n_ids flags_opt flags_req payload_size load_addr entry version rollback min_bl1 min_rom '
          'sig_size stamp payload_crc').split()
CONFIRM, TRIAL, TRIED = 0x4B4F4B4F, 0x4C495254, 0x44495254      # a state word is set when it is hdr_crc ^ this
                                                                # 상태 워드가 hdr_crc와 이 값을 XOR한 결과와 같으면 설정된 상태다.
TRIED_AT = (32, 48, 64, 80)                 # in the state record, where the confirm word is at 0 and the trial word at 16
                                            # 상태 레코드에서 confirm 워드는 0, trial 워드는 16에 있다.
REJECT = {0x10: 'read', 0x11: 'magic', 0x12: 'header version', 0x13: 'header CRC', 0x14: 'type', 0x15: 'required features',
          0x16: 'CPU kind', 0x17: 'identity', 0x18: 'range', 0x19: 'ROM version', 0x1A: 'BL1 version', 0x1B: 'rollback',
          0x20: 'read payload', 0x21: 'payload CRC'}
# layout -> {slot: (file suffix, where, byte offset there)}
# 레이아웃별 {slot: (파일 접미사, 위치, 해당 위치에서의 바이트 오프셋)}
PLACES = {1: {3: ('.boot1', 'eMMC boot area 1', 0x10000), 4: ('.boot2', 'eMMC boot area 2', 0x10000)},
          2: {3: ('', 'eMMC user area', 0x120000), 4: ('', 'eMMC user area', 0x190000)},
          3: {3: ('', 'SPI NOR', 0x020000), 4: ('', 'SPI NOR', 0x090000)}}


class ImageError(Exception):
    """The image cannot be packed, or the file is no image."""


def padded(size):
    """RND() of the contract: up to whole blocks."""
    return (size + BLOCK - 1) // BLOCK * BLOCK


def kind_name(number):
    return next((name for name, row in KINDS.items() if row[0] == number), 'unknown')


class Header:
    """The 128 bytes at the start of an image: a field per name of FIELDS, ids [(chip, board)] (all 8) and hdr_crc."""
    def __init__(self, data):
        words = HEADER.unpack_from(data)
        self.__dict__.update(zip(FIELDS, words))
        self.ids = list(zip(words[-17:-1:2], words[-16:-1:2]))
        self.hdr_crc = words[-1]
        self.computed_crc = zlib.crc32(data[:HEADER.size - 4])

    @property
    def total(self):
        """Bytes from the start of the payload that a loader reads."""
        return padded(self.payload_size) + padded(self.sig_size)


def range_error(h, code_ram, loader_size):
    """Check 0x18: the reason, or ''. code_ram: (base, size) or None; loader_size: its last bytes that are not available."""
    if not 8 <= h.payload_size <= ROOM:
        return f'payload of {h.payload_size} bytes: must be 8..{ROOM}'
    if h.sig_size > MAX_SIGNATURE:
        return f'signature block of {h.sig_size} bytes: at most {MAX_SIGNATURE}'
    if h.total > ROOM:
        return f'payload and signature block take {h.total} bytes, a slot has room for {ROOM}'
    if h.load_addr % 4 or h.entry % 4:
        return f'load address {h.load_addr:#x}, entry {h.entry:#x}: must be multiples of 4'
    if not h.load_addr <= h.entry <= h.load_addr + h.payload_size - 8:
        return f'entry {h.entry:#x} is outside the payload'
    if code_ram:
        base, end = code_ram[0], code_ram[0] + code_ram[1] - loader_size
        if not (base <= h.load_addr and h.load_addr + h.total <= end):
            return (f'{h.load_addr:#x}..{h.load_addr + h.total:#x} (whole blocks, signature included) is not inside the '
                    f'{"part of the code RAM below the loader" if loader_size else "code RAM"}, {base:#x}..{end:#x}')
    return ''


# code: 0 = usable, else that of contract 2.3; crc_fits: None when the file does not hold the payload; extra: bytes behind
# the image, which the updater refuses; unchecked: what needed a fact that was not given.
# code는 0이면 사용 가능하며 나머지는 규약 2.3을 따른다. 파일에 페이로드가 없으면 crc_fits는 None이다. extra는 이미지 뒤에 붙은
# 바이트로, 업데이터는 이를 거부한다. unchecked는 필요한 정보가 없어 검사하지 못한 항목이다.
Verdict = collections.namedtuple('Verdict', 'code reason crc_fits extra unchecked')


def verify(data, chip, board=0, bl1=None, rom=None, accept=None, code_ram=None, loader_size=0, floor=None, image_type=FIRMWARE):
    """The checks of a loader on an image file, in its order. Returns a Verdict.

    chip, board: identity of the device, board 0: unknown. bl1: version of the BL1 that loads the image, None: the ROM
    does it. rom: version of the ROM. accept: numbers of the CPU kinds that the chip executes. code_ram: (base, size);
    loader_size: bytes at its end that belong to a BL1. floor: lowest anti-rollback level.
    image_type: a number of TYPES, what the slot is for."""
    if len(data) < PAYLOAD_AT:
        return Verdict(0x10, f'the file has {len(data)} bytes, the payload of an image begins at {PAYLOAD_AT}', None, 0, [])
    h, unchecked = Header(data), []
    whole = h.payload_size <= len(data) - PAYLOAD_AT
    crc = zlib.crc32(data[PAYLOAD_AT:PAYLOAD_AT + h.payload_size]) if whole else None
    fits = crc == h.payload_crc if whole else None

    def header_checks():
        yield 0x11, h.magic != MAGIC, f'{h.magic:#010x} is not {MAGIC:#010x}'
        yield 0x12, h.hdr_version != HEADER_VERSION, f'{h.hdr_version} is not {HEADER_VERSION}'
        yield 0x13, h.hdr_crc != h.computed_crc, f'computed {h.computed_crc:08X}, stored {h.hdr_crc:08X}'
        yield 0x14, h.type != image_type, f'{h.type} ({TYPES.get(h.type, "unknown")}) is not a {TYPES[image_type]}'
        yield 0x15, h.flags_req != 0, f'unknown bits {h.flags_req:#06x}'
        if accept is None:
            unchecked.append(f'CPU kind {h.cpu:#04x} ({kind_name(h.cpu)}): needs --accept')
        else:
            yield 0x16, h.cpu not in accept, f'the chip does not execute {h.cpu:#04x} ({kind_name(h.cpu)})'
        yield (0x17, not any(c == chip and (b == 0 or board in (0, b)) for c, b in h.ids[:min(h.n_ids, 8)]),
               f'chip {chip:#06x}, board {board:#06x} is not in the list of the image: {id_text(h)}')
        if code_ram is None:
            unchecked.append(f'place in code RAM, {h.load_addr:#x}..{h.load_addr + h.total:#x}: needs --code-ram')
        reason = range_error(h, code_ram, loader_size if bl1 is not None else 0)
        yield 0x18, bool(reason), reason
        if rom is not None:
            yield 0x19, h.min_rom > rom, f'the image needs ROM version {h.min_rom}, this is {rom}'
        elif h.min_rom:
            unchecked.append(f'ROM version {h.min_rom} or later: needs --rom')
        if bl1 is not None:
            yield 0x1A, h.min_bl1 > bl1, f'the image needs BL1 version {h.min_bl1}, this is {bl1}'
        elif rom is not None:
            yield 0x1A, h.min_bl1 != 0, f'the image needs a BL1 of version {h.min_bl1}, the ROM does not start it'
        elif h.min_bl1:
            unchecked.append(f'BL1 version {h.min_bl1} or later: needs --bl1 or --rom')
        if floor is not None:
            yield 0x1B, h.rollback < floor, f'level {h.rollback} is below {floor}'
        elif h.rollback:
            unchecked.append(f'anti-rollback level {h.rollback}: needs --floor')

    for code, bad, reason in header_checks():
        if bad:
            return Verdict(code, reason, fits, 0, [])
    have = len(data) - PAYLOAD_AT
    if have < h.total:
        return Verdict(0x20, f'the file ends {h.total - have} bytes before the end of the image', fits, 0, unchecked)
    if not fits:
        return Verdict(0x21, f'computed {crc:08X}, stored {h.payload_crc:08X}', fits, 0, unchecked)
    return Verdict(0, '', True, have - h.total, unchecked)


def slot_state(data):
    """What a slot with this content is for the updater: EMPTY, INVALID, CONFIRMED, PENDING, TRIED or NEW. INVALID: a
    check failed that needs no fact of the device."""
    if set(data[:BLOCK]) in ({0}, {0xFF}):
        return 'EMPTY'
    if len(data) < STATE_AT + BLOCK:
        return 'INVALID'
    h = Header(data)
    if (h.magic != MAGIC or h.hdr_version != HEADER_VERSION or h.hdr_crc != h.computed_crc or h.type != FIRMWARE or h.flags_req
            or range_error(h, None, 0)):
        return 'INVALID'

    def is_set(at, mark):
        return struct.unpack_from('<I', data, STATE_AT + at)[0] == h.hdr_crc ^ mark
    if is_set(0, CONFIRM):
        return 'CONFIRMED'
    if is_set(16, TRIAL):
        return 'TRIED' if any(is_set(at, TRIED) for at in TRIED_AT) else 'PENDING'
    return 'NEW'


# ---- pack
# ---- 패킹(pack)


def elf_payload(elf, cpu):
    """(payload, load address, entry) of a linked firmware for the CPU kind with the name `cpu`."""
    _, machine, _, _, tags = KINDS[cpu]
    if elf.type != 2 or elf.machine != machine:
        raise ImageError(f'{elf.path}: not a linked firmware for {cpu} (ELF type {elf.type}, machine {elf.machine})')
    if machine == EM_ARM:
        have = (elf.attributes() or {}).get(6)
        if have not in tags[6]:
            raise ImageError(f'{elf.path}: built for another CPU than {cpu}: Tag_CPU_arch is {have}, not '
                             f'{" or ".join(map(str, tags[6]))}')
    parts = sorted((paddr, offset, size) for kind, offset, _, paddr, size, _, _, _ in elf.segments if kind == PT_LOAD and size)
    if not parts:
        raise ImageError(f'{elf.path}: stores nothing: no loadable segment has contents')
    load, end = parts[0][0], max(paddr + size for paddr, _, size in parts)
    if end - load > ROOM:                               # before the gaps are filled
                                                        # 빈 구간을 채우기 전
        raise ImageError(f'{elf.path}: {load:#x}..{end:#x} are {end - load} bytes, a slot has room for {ROOM}')
    payload, at = b'', load
    for paddr, offset, size in parts:
        if paddr < at:
            raise ImageError(f'{elf.path}: two segments are loaded to {paddr:#x}')
        if offset + size > len(elf.data):
            raise ImageError(f'{elf.path}: truncated')
        payload += bytes(paddr - at) + elf.data[offset:offset + size]
        at = paddr + size
    name = 'kw_vectors' if machine == EM_ARM else 'kw_reset'
    entry = elf.symbol(name)
    if entry is None:
        raise ImageError(f'{elf.path}: no symbol {name}: the entry of the image')
    return payload, load, entry


def check_vectors(payload, load, entry, data_ram):
    """What the core reads from the vector table when a loader starts the image."""
    stack, start = struct.unpack_from('<II', payload, entry - load)
    if not start & 1 or not load <= start - 1 < load + len(payload):
        raise ImageError(f'vector table at {entry:#x}: the start address {start:#010x} is not a Thumb function of the payload')
    if data_ram and not data_ram[0] < stack <= data_ram[0] + data_ram[1]:       # the stack grows down from its end
        # 스택은 끝에서 낮은 주소 쪽으로 자란다.
        raise ImageError(f'vector table at {entry:#x}: the initial stack pointer {stack:#010x} is outside data RAM')


def check_signature(block):
    if 4 <= len(block) <= MAX_SIGNATURE:
        scheme, size = struct.unpack_from('<HH', block)
        if scheme and 4 + size <= len(block):
            return
    raise ImageError(f'signature block of {len(block)} bytes: must be the number of a scheme (2 bytes, not 0), the length '
                     f'of its data (2 bytes) and the data, together at most {MAX_SIGNATURE} bytes')


def build(payload, load, entry, a, notes):
    """(image file, bytes that a signature covers). a: the arguments of pack; notes: a list that gets messages."""
    if a.direct and a.min_bl1:
        raise ImageError(f'--direct with --min-bl1 {a.min_bl1}: the first is for the ROM only, the second for a BL1 only')
    if not a.loader_size <= a.code_ram[1]:
        raise ImageError(f'--loader-size {a.loader_size:#x} is larger than the code RAM')
    signature = a.signature or bytes(a.sig_size or 0)
    if signature and not a.signature:
        notes.append('the signature block is empty: a loader that checks signatures refuses the image')
    ids = [word for pair in a.ids + [(0, 0)] * (8 - len(a.ids)) for word in pair]
    number, stamp = KINDS[a.cpu][0], a.stamp
    while True:
        head = HEADER.pack(MAGIC, HEADER_VERSION, FIRMWARE, number, len(a.ids), 0, 0, len(payload), load, entry, a.version,
                           a.rollback, a.min_bl1, a.min_rom, len(signature), stamp, zlib.crc32(payload), *ids, 0)
        crc = zlib.crc32(head[:-4])
        # an erased state record, all 0 or all 1, must never read as "confirmed", "trial" or "tried"
        # 지워진 상태 레코드(모두 0 또는 모두 1)를 "confirmed", "trial", "tried" 중 하나로 해석하면 안 된다.
        if all(crc ^ mark not in (0, 0xFFFFFFFF) for mark in (CONFIRM, TRIAL, TRIED)):
            break
        stamp = (stamp + 1) & 0xFFFFFFFF
        notes.append(f'stamp {stamp:#x} instead of {a.stamp:#x}: the header CRC {crc:08X} is not allowed')
    head = head[:-4] + struct.pack('<I', crc)
    reason = range_error(Header(head), a.code_ram, 0 if a.direct else a.loader_size)
    if reason:
        raise ImageError(reason)
    if number < 0x10:                                   # Cortex-M: the entry is a vector table
                                                        # Cortex-M의 진입점은 벡터 테이블이다.
        check_vectors(payload, load, entry, a.data_ram)
    state = bytearray(b'\xff' * BLOCK)
    if a.state != 'new':
        at, mark = {'confirmed': (0, CONFIRM), 'trial': (16, TRIAL)}[a.state]
        struct.pack_into('<I', state, at, crc ^ mark)
    image = (head.ljust(BLOCK, b'\xff') + state).ljust(PAYLOAD_AT, b'\xff')
    for part in (payload, signature):
        image += part.ljust(padded(len(part)), b'\0')
    return image, head[:-4] + payload


def write_file(path, data):
    tmp = f'{path}.tmp{os.getpid()}'
    with open(tmp, 'wb') as f:
        f.write(data)
    os.replace(tmp, path)


def read_file(path):
    with open(path, 'rb') as f:
        return f.read()


def cmd_pack(a):
    remove_report(a.output)                             # no file of an earlier run when this one is refused
                                                        # 이번 실행이 거부되면 이전 실행에서 만든 파일도 남기지 않는다.
    remove_report(a.to_sign)
    if a.raw:
        payload, load = read_file(a.raw), a.load
        entry = load if a.entry is None else a.entry
    else:
        payload, load, entry = elf_payload(Elf(a.elf), a.cpu)
    a.signature = b''
    if a.sig:
        a.signature = read_file(a.sig)
        check_signature(a.signature)
        if a.sig_size not in (None, len(a.signature)):
            raise ImageError(f'{a.sig} has {len(a.signature)} bytes, --sig-size says {a.sig_size}')
    notes = []
    image, covered = build(payload, load, entry, a, notes)
    if a.to_sign:
        write_file(a.to_sign, covered)
    write_file(a.output, image)
    for line in notes:
        print(f'kwimg: note: {a.output}: {line}')
    return 0


# ---- info, verify, medium
# ---- 정보 조회, 검증, 매체(info, verify, medium)


def id_text(h):
    return ' '.join(f'{chip:#06x}:{f"{board:#06x}" if board else "any"}' for chip, board in h.ids[:min(h.n_ids, 8)]) or 'none'


def cmd_info(a):
    data = read_file(a.image)
    if len(data) < PAYLOAD_AT or struct.unpack_from('<I', data)[0] != MAGIC:
        raise ImageError(f'{a.image}: not an image file: no header with the magic number')
    h = Header(data)
    body = data[PAYLOAD_AT:PAYLOAD_AT + h.payload_size]
    crc = 'not in the file' if len(body) < h.payload_size else \
        'fits' if zlib.crc32(body) == h.payload_crc else f'WRONG, computed {zlib.crc32(body):08X}'
    scheme = data[PAYLOAD_AT + padded(h.payload_size):][:2]
    scheme = f'scheme {scheme[0] | scheme[1] << 8:#06x}' if len(scheme) == 2 else 'not in the file'
    words = {0: ('confirm', CONFIRM), 16: ('trial', TRIAL), **{at: (f'tried[{i}]', TRIED) for i, at in enumerate(TRIED_AT)}}
    marks = [name for at, (name, mark) in words.items() if struct.unpack_from('<I', data, STATE_AT + at)[0] == h.hdr_crc ^ mark]
    for name, text in (
            ('type', f'{h.type} ({TYPES.get(h.type, "unknown")}), header version {h.hdr_version}'),
            ('version', f'{h.version} ({h.version:#010x})'),
            ('cpu', f'{h.cpu:#04x} ({kind_name(h.cpu)})'),
            ('runs on', id_text(h)),
            ('payload', f'{h.payload_size} bytes at {h.load_addr:#010x}, entry {h.entry:#010x}'),
            ('payload crc', f'{h.payload_crc:08X} {crc}'),
            ('signature', f'{h.sig_size} bytes, {scheme}' if h.sig_size else 'none'),
            ('needs', f'BL1 version {h.min_bl1}, ROM version {h.min_rom}  (0: any, without a BL1 too)'),
            ('rollback', h.rollback),
            ('stamp', f'{h.stamp:#010x}'),
            ('flags', f'optional {h.flags_opt:#06x}, required {h.flags_req:#06x}'),
            ('header crc', f'{h.hdr_crc:08X} ' + ('fits' if h.hdr_crc == h.computed_crc else f'WRONG, computed {h.computed_crc:08X}')),
            ('state', f'{slot_state(data)}  (words set: {" ".join(marks) or "none"})'),
            ('file', f'{len(data)} bytes, the image has {PAYLOAD_AT + h.total}')):
        print(f'{name:<12} {text}')
    return 0


def cmd_verify(a):
    v = verify(read_file(a.image), a.chip, a.board, a.bl1, a.rom, a.accept and {KINDS[k][0] for k in a.accept}, a.code_ram,
               a.loader_size, a.floor)
    crc = {True: 'payload CRC fits', False: 'payload CRC does not fit', None: 'payload is not complete'}[v.crc_fits]
    if v.code:
        print(f'{a.image}: reject code {v.code:#04x} ({REJECT[v.code]}): {v.reason}; {crc}')
    else:
        print(f'{a.image}: usable (0x00); {crc}')
    for line in v.unchecked:
        print(f'{a.image}: not checked: {line}')
    if v.extra:
        print(f'{a.image}: {v.extra} bytes behind the image: the updater refuses the file')
    return 1 if v.code or v.extra else 0


def cmd_medium(a):
    slots = dict(a.slot)
    if len(slots) != len(a.slot):
        raise ImageError('--slot: a slot is named twice')
    files = {}                                          # path -> (where, address, contents)
                                                        # 경로별 (위치, 주소, 내용)
    for slot, path in sorted(slots.items()):
        data = read_file(path)
        state = slot_state(data)
        h = Header(data) if state not in ('EMPTY', 'INVALID') else None
        if not h or len(data) != PAYLOAD_AT + h.total or zlib.crc32(data[PAYLOAD_AT:PAYLOAD_AT + h.payload_size]) != h.payload_crc:
            raise ImageError(f'{path}: not a sound firmware image: see kwimg.py info and verify')
        suffix, where, at = PLACES[a.layout][slot]
        _, first, body = files.get(a.output + suffix, (where, at, b''))
        files[a.output + suffix] = where, first, body + data.ljust(SLOT_SIZE, b'\xff')
    for path, (where, at, body) in files.items():
        write_file(path, body)
        print(f'{path}: {len(body)} bytes for {where}, byte {at:#x}')
    return 0


# ---- send
# ---- 전송(send)

WORDS = {'bl1': 1, 'fw': FIRMWARE}          # the word of the shell command: the type of the image
                                            # 셸 명령에서 이미지 종류를 나타내는 단어
ANSWER = 15                                 # seconds until the shell answers a command or judges the finished image
                                            # 셸이 명령에 응답하거나 완성된 이미지를 판정할 때까지의 시간(초)
ERASE = 90                                  # seconds until a flash has erased the largest slot: 112 sectors of 400 ms, twice
                                            # 플래시에서 가장 큰 slot을 지우는 시간(초)이다. 섹터 112개를 각각 400 ms씩 두 번
                                            # 지운다.


class SerialPort:
    """A terminal device, 8N1, raw."""

    def __init__(self, path, baud):
        try:
            import termios
            import tty
        except ImportError:
            raise ImageError('send needs a POSIX system: this one has no termios') from None
        speed = getattr(termios, f'B{baud}', None)
        if speed is None:
            raise ImageError(f'--baud {baud}: this system does not know that rate')
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        try:
            tty.setraw(self.fd)
            mode = termios.tcgetattr(self.fd)
            mode[2] = mode[2] & ~(termios.PARENB | termios.CSTOPB | termios.CSIZE | getattr(termios, 'CRTSCTS', 0)) \
                | termios.CS8 | termios.CREAD | termios.CLOCAL
            mode[4] = mode[5] = speed
            termios.tcsetattr(self.fd, termios.TCSAFLUSH, mode)
        except termios.error as e:
            os.close(self.fd)
            raise ImageError(f'{path}: not a serial port: {e.args[-1]}') from None

    def read(self, seconds):
        """What has come, b'' after so many seconds without anything."""
        import select
        if not select.select([self.fd], [], [], seconds)[0]:
            return b''
        data = os.read(self.fd, 4096)
        if not data:
            raise ImageError('the port was closed')
        return data

    def write(self, data):
        import select
        while data:
            if not select.select([], [self.fd], [], ANSWER)[1]:
                raise ImageError(f'the port takes no data for {ANSWER} s')
            data = data[os.write(self.fd, data[:256]):]

    def close(self):
        os.close(self.fd)


def upload(port, data, word, downgrade=False, force=False, say=lambda text: None):
    """The two steps of "update put" with the image file `data`. port: an object with read(seconds) and write(data) as
    SerialPort has them. Returns the text of the refusal, None when the image is installed."""
    seen = b''                                          # from the line that is not complete yet
                                                        # 아직 완성되지 않은 줄에서 가져온다.

    def answer(seconds):
        """The next line that means something to this command: a prompt '>N', or its result. Other threads print, too."""
        nonlocal seen
        end = time.monotonic() + seconds
        while True:
            line, newline, rest = seen.partition(b'\n')
            if newline:
                seen = rest
                text = line.strip().decode('ascii', 'replace')
                if re.fullmatch(r'>\d+|ok|error: .*|refused: .*|usage: .*|.*: command not found.*', text):
                    return text
                continue
            left = end - time.monotonic()
            more = port.read(left) if left > 0 else b''
            if not more:
                raise ImageError(f'no answer for {seconds} s')
            seen += more

    def refusal(text):
        return f'{text}; {answer(ANSWER)}' if text.startswith('refused: ') else text

    port.write(b'\x03')                                 # drops what somebody has typed
                                                        # 누군가 입력해 둔 내용은 버린다.
    port.write(f'update put {word} {len(data)}{" down" * downgrade}{" force" * force}\r'.encode())
    for part, seconds in ((data[:BLOCK], ANSWER), (data[BLOCK:], ERASE)):
        text = answer(seconds)
        if not text.startswith('>'):
            return refusal(text)
        if text != f'>{len(part)}':
            raise ImageError(f'the device asks for {text[1:]} bytes, {len(part)} are next')
        say(f'{len(part)} bytes')
        port.write(part)
    # Most of the last part is still on its way, at 9600 baud 960 bytes in a second.
    # 마지막 부분은 대부분 아직 전송 중이다. 9600 baud에서는 초당 960바이트를 보낸다.
    text = answer(ANSWER + len(data) // 900)
    return None if text == 'ok' else refusal(text)


def cmd_send(a):
    data = read_file(a.image)
    h = Header(data) if len(data) >= PAYLOAD_AT else None
    if not h or h.magic != MAGIC or h.hdr_crc != h.computed_crc or len(data) != PAYLOAD_AT + h.total:
        raise ImageError(f'{a.image}: not a complete image file: see kwimg.py info')
    if h.type != WORDS[a.type]:
        raise ImageError(f'{a.image}: its type is {h.type} ({TYPES.get(h.type, "unknown")}), not {a.type}')
    port = SerialPort(a.port, a.baud)
    try:
        why = upload(port, data, a.type, a.downgrade, a.force, lambda text: print(f'{a.port}: {text}', flush=True))
    finally:
        port.close()
    print(f'{a.port}: {why or f"version {h.version} is installed; update status shows its slot, update trial starts it"}')
    if not why and h.type == FIRMWARE:
        print(f'{a.port}: behind a BL1 the next reset of any cause tries it, too, and without a watchdog')
    return 1 if why else 0


# ---- command line
# ---- 명령행


def number(bits):
    def parse(text):
        value = int(text, 0)
        if not 0 <= value < 1 << bits:
            raise argparse.ArgumentTypeError(f'{text}: must be 0..{(1 << bits) - 1:#x}')
        return value
    parse.__name__ = 'number'                           # argparse: "invalid number value"
                                                        # argparse의 "invalid number value" 오류
    return parse


def pair(text):
    first, colon, second = text.partition(':')
    if not colon:
        raise ValueError(text)
    return int(first, 0), int(second, 0)


def identity(text):
    chip, board = pair(text)
    if not 0 < chip < 0xFFFF or not 0 <= board <= 0xFFFF:
        raise argparse.ArgumentTypeError(f'{text}: a chip id is 1..0xfffe, a board id 0..0xffff')
    return chip, board


def region(text):
    base, size = pair(text)
    if base < 0 or base % 4 or size <= 0 or base + size > 1 << 32:
        raise argparse.ArgumentTypeError(f'{text}: not a range of 32-bit addresses')
    return base, size


def slot_file(text):
    slot, equal, path = text.partition('=')
    if slot not in ('3', '4') or not equal or not path:
        raise argparse.ArgumentTypeError(f'{text}: expected 3=FILE or 4=FILE, the slots of a firmware')
    return int(slot), path


def main():
    p = argparse.ArgumentParser(prog='kwimg.py', description=__doc__.split('\n')[0])
    sub = p.add_subparsers(dest='cmd', required=True)
    u32, u16, kinds = number(32), number(16), [k for k, row in KINDS.items() if row[1]]
    s = sub.add_parser('pack')
    s.set_defaults(fn=cmd_pack)
    s.add_argument('elf', nargs='?', metavar='FIRMWARE.elf')
    s.add_argument('--raw', metavar='PAYLOAD')
    s.add_argument('--load', type=u32)
    s.add_argument('--entry', type=u32)
    s.add_argument('-o', dest='output', required=True)
    s.add_argument('--version', type=u32, required=True)
    s.add_argument('--cpu', choices=kinds, required=True, metavar='KIND')
    s.add_argument('--id', dest='ids', type=identity, action='append', required=True, metavar='CHIP:BOARD')
    s.add_argument('--code-ram', type=region, required=True, metavar='BASE:SIZE')
    s.add_argument('--loader-size', type=u32, required=True)
    s.add_argument('--data-ram', type=region, metavar='BASE:SIZE')
    s.add_argument('--min-bl1', type=u32, default=0)
    s.add_argument('--min-rom', type=u16, default=0)
    s.add_argument('--rollback', type=u32, default=0)
    s.add_argument('--stamp', type=u32, default=0)
    s.add_argument('--state', choices=('new', 'trial', 'confirmed'), default='new')
    s.add_argument('--direct', action='store_true')
    s.add_argument('--sig-size', type=u16)
    s.add_argument('--sig', metavar='FILE')
    s.add_argument('--to-sign', metavar='FILE')
    s = sub.add_parser('info')
    s.set_defaults(fn=cmd_info)
    s.add_argument('image')
    s = sub.add_parser('verify')
    s.set_defaults(fn=cmd_verify)
    s.add_argument('image')
    s.add_argument('--chip', type=u16, required=True)
    s.add_argument('--board', type=u16, default=0)
    s.add_argument('--bl1', type=u32, metavar='VERSION')
    s.add_argument('--rom', type=u16, metavar='VERSION')
    s.add_argument('--accept', action='append', choices=kinds, metavar='KIND')
    s.add_argument('--code-ram', type=region, metavar='BASE:SIZE')
    s.add_argument('--loader-size', type=u32, default=0)
    s.add_argument('--floor', type=u32)
    s = sub.add_parser('medium')
    s.set_defaults(fn=cmd_medium)
    s.add_argument('--layout', type=int, choices=sorted(PLACES), required=True)
    s.add_argument('-o', dest='output', required=True)
    s.add_argument('--slot', type=slot_file, action='append', required=True, metavar='N=FILE')
    s = sub.add_parser('send')
    s.set_defaults(fn=cmd_send)
    s.add_argument('port', metavar='PORT')
    s.add_argument('image')
    s.add_argument('type', choices=sorted(WORDS))
    s.add_argument('--downgrade', action='store_true')
    s.add_argument('--force', action='store_true')
    s.add_argument('--baud', type=u32, default=115200)
    a = p.parse_args()
    if a.cmd == 'pack':
        if bool(a.elf) == bool(a.raw):
            p.error('pack: name either FIRMWARE.elf or --raw PAYLOAD')
        if bool(a.raw) != (a.load is not None) or (a.entry is not None and not a.raw):
            p.error('pack: --raw needs --load ADDR; --load and --entry are for --raw only')
        if len(a.ids) > 8 or len(set(a.ids)) != len(a.ids):
            p.error('pack: --id: at most 8, each of them once')
        if a.sig_size is not None and (a.sig_size > MAX_SIGNATURE or 0 < a.sig_size < 4):
            p.error(f'pack: --sig-size: 0 (none) or 4..{MAX_SIGNATURE}')
    if a.cmd == 'verify' and a.loader_size and not a.code_ram:
        p.error('verify: --loader-size needs --code-ram')
    try:
        return a.fn(a)
    except ImageError as e:
        print(f'kwimg: error: {e}', file=sys.stderr)
        return 1
    except (ElfError, OSError) as e:
        print(f'kwimg: error: {e}', file=sys.stderr)
        return 2


if __name__ == '__main__':
    sys.exit(main())

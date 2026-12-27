"""Who an image is: the identity block and the build id (include/kw/ident.h) of ELF, .img and .bin files and of a running
device, and the ELF file that belongs to a build id.

    who = of_file(path)                     # Identity
    who = of_device(device)                 # Identity; the device sends 8 bytes of its build id
    elf = find_elf(who.build_id, files)     # (path, kwelf.Elf), or None
"""
import collections
import glob
import os
import re
import struct

import kwelf
import kwimg

from .mline import Line, Reader
from .run import Stop

BLOCK = struct.Struct('<IBBHIIIHHI')                # struct kw_image_info
                                                    # struct kw_image_info 구조체
MAGIC = 0x4949574B
NOTE = bytes.fromhex('040000001400000003000000474e5500')        # name size 4, id size 20, type 3 (build id), "GNU"
                                                                # 이름 크기 4, ID 크기 20, 종류 3(빌드 ID), "GNU"
ID_BYTES = 20
DIRTY, PLACEHOLDER, NO_SOURCE = 1, 2, 4             # KW_IMAGE_F_*
                                                    # KW_IMAGE_F_* 플래그

Identity = collections.namedtuple('Identity', 'kw_version image_version build_id source_id flags chip board cpu tick_hz')


# ---- files
# 파일

def in_bytes(data):
    """The Identity in the bytes of a load image, or None: the block at a multiple of 4 with the note of the build id
    behind it, which nothing else in an image looks like."""
    head, at = struct.pack('<IB', MAGIC, BLOCK.size), 0
    while (at := data.find(head, at)) >= 0:
        note = at + BLOCK.size
        if at % 4 == 0 and data[note:note + len(NOTE)] == NOTE and len(data) >= note + len(NOTE) + ID_BYTES:
            _, _, cpu, flags, kw, image, source, chip, board, tick = BLOCK.unpack_from(data, at)
            start = note + len(NOTE)
            return Identity(kw, image, data[start:start + ID_BYTES], source, flags, chip, board, cpu, tick)
        at += 1
    return None


def build_id(elf):
    """The build id of a kwelf.Elf, or b''. A file that some other linker run has made may have a note without the block."""
    for s in elf.sections:
        note = elf.contents(s) if s.name == '.note.gnu.build-id' else b''
        if note[:len(NOTE)] == NOTE and len(note) >= len(NOTE) + ID_BYTES:
            return note[len(NOTE):len(NOTE) + ID_BYTES]
    return b''


def of_file(path):
    """The Identity of an ELF, .img or .bin file; what it is decides its contents, not its name. Stop with status 1 if there
    is none."""
    try:
        with open(path, 'rb') as f:
            data = f.read()
    except OSError as e:
        raise Stop(f'{path}: {e.strerror}') from None
    if data[:4] == b'\x7fELF':
        try:
            elf = kwelf.Elf(path, data)
        except kwelf.ElfError as e:
            raise Stop(str(e), 1) from None
        found = in_bytes(b''.join(elf.contents(s) for name in ('.kw_info', '.note.gnu.build-id')
                                  for s in elf.sections if s.name == name))
    elif data[:4] == struct.pack('<I', kwimg.MAGIC):
        if len(data) < kwimg.PAYLOAD_AT:
            raise Stop(f'{path}: the image is cut off: {len(data)} bytes', 1)
        found = in_bytes(data[kwimg.PAYLOAD_AT:kwimg.PAYLOAD_AT + kwimg.Header(data).payload_size])
    else:
        found = in_bytes(data)
    if not found:
        raise Stop(f'{path}: holds no identity: not an image, or built with KW_CFG_IMAGE_INFO=0', 1)
    return found


def candidates(files, releases):
    """The ELF files of --elf and --release: the files as they are, and every *.elf below the directories."""
    found = list(files or ())
    for directory in releases or ():
        if not os.path.isdir(directory):
            raise Stop(f'{directory}: not a directory')
        found += sorted(glob.glob(os.path.join(glob.escape(directory), '**', '*.elf'), recursive=True))
    return found


def find_elf(wanted, files):
    """(path, Elf) of the first file whose build id begins with the bytes `wanted`, or None. A file that is no ELF file stops:
    somebody has named it."""
    for path in files if wanted else ():
        try:
            elf = kwelf.Elf(path)
        except (OSError, kwelf.ElfError) as e:
            raise Stop(f'{path}: {e.strerror}' if isinstance(e, OSError) else str(e)) from None
        if build_id(elf).startswith(wanted):
            return path, elf
    return None


# ---- devices
# 장치

def from_line(line):
    """The Identity of a $KV line; ValueError if it is none."""
    if line.type != 'V' or len(line.fields) < 9:
        raise ValueError(f'no $KV line: {line}')
    kw, image, high, low, source, flags, place, cpu, tick = line.numbers()[:9]
    return Identity(kw, image, struct.pack('>II', high, low), source, flags, place >> 16, place & 0xFFFF, cpu, tick)


def ask(device, command, done, seconds=3.0):
    """Runs a command of the shell and returns the machine lines that come, up to and with the first one for which done(line)
    is true. The caller sees from the last one whether it came. The wait ends when the device has said nothing for `seconds`,
    after ten times that in any case (a log goes on for ever), or at the end of the stream."""
    device.write(b'\x03' + command.encode() + b'\r')    # Ctrl-C: what somebody has typed before is dropped
                                                        # Ctrl-C를 누르면 앞서 입력한 내용은 버린다.
    reader, lines, start = Reader(), [], device.now()
    heard = start
    while device.now() - heard < seconds and device.now() - start < 10 * seconds:
        data = device.read(0.1)
        if data is None:
            break
        if data:
            heard = device.now()
        for item in reader.feed(data):
            if isinstance(item, Line):
                lines.append(item)
                if done(item):
                    return lines
    return lines


def of_device(device, tries=3):
    """The Identity of the image that runs. Stop with status 1 if the device does not say."""
    for _ in range(tries):
        lines = ask(device, 'version', lambda line: line.type == 'V')
        if lines and lines[-1].type == 'V':
            try:
                return from_line(lines[-1])
            except ValueError as e:
                raise Stop(f'{device.name}: {e}', 1) from None
    raise Stop(f'{device.name}: no answer to the command "version": is the shell there, with KW_CFG_DIAG_SHELL=1?', 1)


# ---- text
# 텍스트

def dotted(number):
    """KW_VERSION_NUMBER for people."""
    return f'{number >> 16}.{number >> 8 & 0xFF}.{number & 0xFF}'


def cpu_name(root, kind):
    """The name of a KW_CPU_KIND_* number, from the table in include/kw/cpu_kind.h."""
    with open(os.path.join(root, 'include', 'kw', 'cpu_kind.h'), encoding='utf-8') as f:
        rows = re.findall(r'^#define KW_CPU_KIND_\w+\s+(0x[0-9a-fA-F]+)u\s*/\* (\S+)', f.read(), re.M)
    return next((name for number, name in rows if int(number, 16) == kind), f'CPU kind {kind:#04x}')


def commit(who):
    if who.flags & NO_SOURCE:
        return 'unknown'
    return f'{who.source_id:08x}' + (' with changes' if who.flags & DIRTY else '')


def describe(root, who):
    """[(name, text)] of an Identity."""
    rows = [('kw-rtos', dotted(who.kw_version)), ('image version', str(who.image_version)), ('build id', who.build_id.hex()),
            ('commit', commit(who)), ('CPU', cpu_name(root, who.cpu)),
            ('built for', f'chip 0x{who.chip:04X}, board 0x{who.board:04X}' if who.chip else 'a board without boot ids'),
            ('tick', f'{who.tick_hz} Hz')]
    return rows + ([('placeholder', 'the numbers of this board are invented')] if who.flags & PLACEHOLDER else [])


def tree_version(root):
    """The version of the kw-rtos tree as text, from include/kw/kw_version.h."""
    with open(os.path.join(root, 'include', 'kw', 'kw_version.h'), encoding='utf-8') as f:
        text = f.read()
    found = dict(re.findall(r'^#define KW_VERSION_(MAJOR|MINOR|PATCH|EXTRA)\s+"?([^"\s]*)"?', text, re.M))
    try:
        return f'{int(found["MAJOR"])}.{int(found["MINOR"])}.{int(found["PATCH"])}{found["EXTRA"]}'
    except (KeyError, ValueError):
        raise Stop('include/kw/kw_version.h does not hold the four parts of a version', 1) from None


def version(ctx, a):
    if not a.file:
        print(f'kw-rtos {tree_version(ctx.root)}')
        return 0
    status = 0
    for path in a.file:
        try:
            rows = describe(ctx.root, of_file(path))
        except Stop as e:                               # the other files are still of interest
                                                        # 다른 파일도 여전히 확인할 필요가 있다.
            ctx.say(f'error: {e}')
            status = max(status, e.status)
            continue
        print(path)
        for name, text in rows:
            print(f'  {name:<14} {text}')
    return status

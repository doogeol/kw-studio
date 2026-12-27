"""kw crash: the crash record of a device (include/kw/crash.h) in words. It comes from the command crash of the shell, from a
captured console or from a memory dump, and the ELF file with the build id of the record gives functions and source lines.

    record = Record(data)                   # the bytes from the head to the magic, ValueError if they are no record
    record = from_dump(data)                # looks for it in a dump
"""
import json
import re
import shutil
import struct
import zlib

from . import ident, tables
from .link import FileLink, open_link
from .mline import Line, Reader
from .run import Stop, capture

HEAD = struct.Struct('<8sIIII12s8B2I')              # struct kw_crash_head
                                                    # struct kw_crash_head 구조체
TAIL = struct.Struct('<HBBII')                      # struct kw_crash_tail without the ledger
                                                    # 이력을 제외한 struct kw_crash_tail
MAGIC = {0x5243574B: 'not saved', 0xADBCA8B4: 'saved'}          # KW_CRASH_NEW, KW_CRASH_SAVED
                                                                # KW_CRASH_NEW와 KW_CRASH_SAVED
SMALLEST, LARGEST = 64, 1024
TRIES = 3
SHF_EXECINSTR = 4
FLAGS = ((0x02, 'thread code'), (0x04, 'the thread ran out of stack'), (0x08, 'the thread could be ended'),
         (0x10, 'a stage ran on trial'), (0x20, 'not the first crash of its run'))
F_FRAME = 0x01
FAULTS = (1, 2, 3)                                  # causes whose code is an exception number
                                                    # 코드가 예외 번호인 원인
FATAL, SUPERVISION, PANIC = 4, 5, 6
ARM = 'r0 r1 r2 r3 r12 lr pc xpsr sp cfsr hfsr mmfar bfar exc_return'.split()
RISCV = 'ra a0 a1 a2 a3 a4 a5 a6 a7 pc sp mcause mtval mstatus'.split()
# The member arch: (name, registers, register with a return address, programs that name addresses)
# arch 멤버는 (이름, 레지스터들, 복귀 주소가 있는 레지스터, 주소에 이름을 붙이는 프로그램들)이다.
ARCH = {1: ('Arm', ARM, 'lr', ('arm-none-eabi-addr2line',)),
        2: ('RISC-V', RISCV, 'ra', ('riscv-none-elf-addr2line', 'riscv64-unknown-elf-addr2line', 'riscv32-unknown-elf-addr2line')),
        127: ('host', ARM, 'lr', ())}
ARM_VECTORS = {3: 'HardFault', 4: 'MemManage', 5: 'BusFault', 6: 'UsageFault'}


class Record:
    """The fields of struct kw_crash_head; regs: {name: value}; stack: words from the stack pointer upwards; saved: a copy is in
    the partition. age: starts since the crash, 0 this run, 127 older or unknown; None if nobody has said."""

    def __init__(self, data, age=None):
        if not SMALLEST <= len(data) <= LARGEST or len(data) % 4:
            raise ValueError(f'{len(data)} bytes are no record')
        size, form, arch, crc, magic = TAIL.unpack_from(data, len(data) - TAIL.size)
        if magic not in MAGIC:
            raise ValueError(f'magic 0x{magic:08X}')
        if form != 1:
            raise ValueError(f'format {form}: this tool knows 1')
        if size != len(data) or crc != zlib.crc32(data[:size - 8]):
            raise ValueError('its CRC-32 does not fit')
        self.data, self.arch, self.age, self.saved = bytes(data), arch, age, magic != 0x5243574B
        (self.build_id, self.kw_version, self.image_version, self.time, self.thread, name, self.cause, self.code, self.core,
         self.flags, self.action, nregs, nstack, self.resets, *self.aux) = HEAD.unpack_from(data)
        self.name = name.split(b'\0')[0].decode('latin-1')
        words = struct.unpack_from(f'<{nregs + nstack}I', data, HEAD.size) if HEAD.size + 4 * (nregs + nstack) <= size - 12 else None
        if words is None:
            raise ValueError('more registers and stack than fit')
        self.arch_name, names, self.link, self.tools = ARCH.get(arch, (f'architecture {arch}', (), None, ()))
        self.regs = {names[i] if i < len(names) else f'word{i}': words[i] for i in range(nregs)}
        self.stack = words[nregs:]


# ---- where a record comes from
# 기록의 출처

def ledger_age(word):
    """The age in the ledger, None if the word is none."""
    if word >> 24 != 0x4B or ((word >> 16) + (word >> 8) + word) & 0xFF != 0xFF:
        return None
    return word >> 16 & 0x7F


def from_dump(data):
    """The last record in a dump of the crash area, of a partition or of more RAM. ValueError if there is none that is whole."""
    why = 'no crash record in it'
    for at in range((len(data) - 4) // 4 * 4, 7, -4):
        if struct.unpack_from('<I', data, at)[0] not in MAGIC:
            continue
        size = struct.unpack_from('<H', data, at - 8)[0]
        try:
            if at + 4 < size:
                raise ValueError('it begins before the dump')
            return Record(data[at + 4 - size:at + 4], ledger_age(struct.unpack_from('<I', data, at + 4)[0]) if at + 8 <= len(data) else None)
        except ValueError as e:
            why = f'the crash record is damaged: {e}'
    raise ValueError(why)


class Collector:
    """Puts the $KC lines of one or more answers together by their offsets."""

    def __init__(self):
        self.size, self.words = 0, {}

    def add(self, line):
        try:
            size, offset, *words = line.numbers()
        except ValueError:
            return
        if size != self.size:               # another record
                                            # 다른 기록
            self.size, self.words = size, {}
        self.words.update({offset + 4 * i: word for i, word in enumerate(words)})

    def data(self):
        """The bytes, None while some are missing."""
        want = range(0, self.size, 4)
        if not self.size or any(at not in self.words for at in want):
            return None
        return struct.pack(f'<{len(want)}I', *(self.words[at] for at in want))


def from_console(device):
    """The last whole answer in a captured console, else what the pieces of all answers give."""
    reader, answers, age, seen = Reader(), [], None, False
    while (data := device.read(0.1)) is not None:
        for line in reader.feed(data):
            if not isinstance(line, Line):
                continue
            if line.type == 'S' and line.fields[:1] == ['up']:
                try:
                    age = line.number(6)
                except ValueError:
                    age = None
            if line.type == 'C':
                seen = True
                try:
                    first = line.number(1) == 0
                except ValueError:
                    continue
                if first or not answers:
                    answers.append(Collector())
                answers[-1].add(line)
    if not seen:
        raise Stop(f'{device.name}: no $KC line in it: the device had no record, or nobody asked for it with "crash"', 1)
    whole = [data for answer in answers if (data := answer.data())]
    if not whole:                           # the same record, sent again
                                            # 같은 기록을 다시 보냈다.
        merged = Collector()
        for answer in answers:
            if answer.size == merged.size or not merged.size:
                merged.size = answer.size
                merged.words.update(answer.words)
        whole = [data] if (data := merged.data()) else []
    return whole[-1] if whole else None, age


def has_record(device):
    """(crash, age) of the $KS,up line, None if the device does not say."""
    lines = ident.ask(device, 'status', lambda line: line.type == 'S' and line.fields[:1] == ['up'])
    try:
        return (lines[-1].number(5), lines[-1].number(6)) if lines and lines[-1].fields[:1] == ['up'] else None
    except ValueError:
        return None


def from_device(device):
    """(bytes, age), asked for until no offset is missing."""
    known = next((answer for _ in range(TRIES) if (answer := has_record(device))), None)
    if known and known[0] == 0:
        raise Stop(f'{device.name}: no crash record', 1)
    got = Collector()
    for _ in range(TRIES):
        for line in ident.ask(device, 'crash', lambda line: line.type == 'C' and _ends(line)):
            if line.type == 'C':
                got.add(line)
        if got.data():
            return got.data(), known[1] if known else None
    if not got.size:
        raise Stop(f'{device.name}: no answer to the command "crash": is the shell there, with KW_CFG_DIAG_SHELL=1 and '
                   'KW_CFG_CRASH_RECORD=1, and is there a record?', 1)
    return None, None


def _ends(line):
    try:
        size, offset, *words = line.numbers()
    except ValueError:
        return False
    return offset + 4 * len(words) >= size


# ---- what it means
# 기록의 의미

class Places:
    """Names for code addresses from an ELF file."""

    def __init__(self, path, elf, tools):
        self.path, self.tool = path, next((t for t in tools if shutil.which(t)), None)
        self.code = [(s.addr, s.addr + s.size) for s in elf.sections if s.flags & SHF_EXECINSTR and s.size]
        self.thumb = elf.machine == 40
        self.missing = f'{" or ".join(tools)} is not here: no source lines' if tools and not self.tool else ''

    def is_code(self, address):
        return any(lo <= address < hi for lo, hi in self.code)

    def returns(self, word):
        """The address of the call for a word that can be a return address, else None. It points behind the call, which may be
        the end of a function: two bytes back is inside the call."""
        if self.thumb and not word & 1:
            return None
        address = (word & ~1) - 2
        return address if self.is_code(address) else None

    def name(self, addresses):
        """[text] for the addresses: "function at file:line", functions that are inline there included."""
        if not self.tool or not addresses:
            return [''] * len(addresses)
        out = []
        for address in addresses:
            status, text = capture([self.tool, '-f', '-i', '-p', '-e', self.path, f'0x{address:x}'])
            text = ' '.join(text.split())
            out.append(re.sub(r'(\S*/)([^/\s:]+:\S+)', r'\2', text) if status == 0 and not text.startswith('??') else '')
        return out


def in_words(root, r):
    """[(name, text)] of the head of a record."""
    def word(table, number, other):
        return tables.read(root, table).get(number, (other, ''))

    cause, meaning = word('crash', r.cause, f'cause {r.cause}')
    cause = cause.lower().replace('_', ' ')
    meaning = re.split(r'[;:]', meaning)[0].strip()
    action = 'not recorded' if r.action == 0xFF else word('recovery', r.action, f'{r.action}')[0].lower()
    if r.cause in FAULTS:
        code = ARM_VECTORS.get(r.code, f'exception {r.code}') if r.arch != 2 else f'mcause {r.code}'
    elif r.cause == FATAL:
        code = f'kw_fatal_hook({r.code})'
    elif r.cause == SUPERVISION:
        code = f'client {r.code} "{r.name}" did not check in'
    elif r.cause == PANIC:
        code = f'"{r.name}", value {r.aux[0]} (0x{r.aux[0]:X})'
    else:
        code = f'code {r.code}'
    age = {None: 'not known', 0: 'this run', 1: 'the run before', 127: 'older'}.get(r.age, f'{r.age} starts ago')
    rows = [('cause', f'{cause}: {meaning}' if meaning else cause), ('', code), ('action', action), ('when', f'{r.time * 1.024 / 1000:.3f} s after the start, '
            f'age: {age}, {r.resets} abnormal starts before it'), ('core', str(r.core))]
    if r.thread or r.cause in FAULTS:
        rows.append(('thread', f'"{r.name}" at 0x{r.thread:08X}' if r.thread else 'none'))
    notes = [text for bit, text in FLAGS if r.flags & bit] + ([] if r.flags & F_FRAME or r.cause not in FAULTS else ['the registers could not be saved'])
    if notes:
        rows.append(('notes', '; '.join(notes)))
    return rows + [('kw-rtos', ident.dotted(r.kw_version)), ('image version', str(r.image_version)), ('build id', r.build_id.hex() + '..'),
                   ('copy', 'in the partition' if r.saved else 'none that the record knows of'), ('registers', r.arch_name)]


def places(r, names):
    """(where, callers): [(what, address, text)] for pc and the words that can be return addresses."""
    where, callers = [], []
    if names is None:
        return where, callers
    if 'pc' in r.regs and r.flags & F_FRAME:
        where.append(('pc', r.regs['pc']))
    if r.cause in (FATAL, PANIC):
        word = r.aux[0] if r.cause == FATAL else r.aux[1]
        if names.returns(word) is not None:
            where.append(('called from', names.returns(word)))
    if r.link in r.regs and r.flags & F_FRAME and names.returns(r.regs[r.link]) is not None:
        callers.append((r.link, names.returns(r.regs[r.link])))
    for i, word in enumerate(r.stack):
        if names.returns(word) is not None:
            callers.append((f'sp+{4 * i}', names.returns(word)))
    named = lambda rows: [(what, at, text) for (what, at), text in zip(rows, names.name([at for _, at in rows]))]       # noqa: E731
    return named(where), named(callers)


def report(root, r, names):
    """The record as text."""
    where, callers = places(r, names)
    out = [f'{name:<14} {text}'.rstrip() for name, text in in_words(root, r)]
    line = lambda what, at, text: f'  {what:<12} 0x{at:08X}  {text}'.rstrip()                   # noqa: E731
    if where:
        out += ['', 'where'] + [line(*row) for row in where]
    if callers:
        out += ['', 'possible callers (every word that looks like a return address; no unwinding)'] + [line(*row) for row in callers]
    if r.regs:
        cells = [f'{name:>10} {value:08X}' for name, value in r.regs.items()]
        out += ['', *(' '.join(cells[i:i + 4]) for i in range(0, len(cells), 4))]
    if r.stack:
        out += ['', 'stack']
        out += [f'  {(r.regs.get("sp", 0) + 4 * i) & 0xFFFFFFFF:08X}  ' + ' '.join(f'{w:08X}' for w in r.stack[i:i + 8]) for i in range(0, len(r.stack), 8)]
    return '\n'.join(out)


def result(root, r, names):
    """The record for --json."""
    where, callers = places(r, names)
    rows = lambda found: [{'what': w, 'address': at, 'place': text} for w, at, text in found]       # noqa: E731
    return {'cause': r.cause, 'code': r.code, 'action': r.action, 'flags': r.flags, 'core': r.core, 'thread': r.thread, 'name': r.name,
            'time_ms': round(r.time * 1.024, 3), 'age': r.age, 'abnormal_starts': r.resets, 'aux': r.aux, 'kw_version': r.kw_version,
            'image_version': r.image_version, 'build_id': r.build_id.hex(), 'saved': r.saved, 'arch': r.arch, 'registers': r.regs,
            'stack': list(r.stack), 'where': rows(where), 'callers': rows(callers), 'record': r.data.hex(),
            'text': {name: text for name, text in in_words(root, r) if name}}


# ---- the command
# 명령

def show(ctx, a, r):
    """Prints it. Returns 1 if no file has the build id: the registers alone do not say where."""
    found = ident.find_elf(r.build_id, ident.candidates(a.elf, a.release))
    names = Places(*found, r.tools) if found else None
    print(json.dumps(result(ctx.root, r, names), indent=2) if a.json else report(ctx.root, r, names))
    if not found:
        ctx.say(f'error: no ELF file with the build id {r.build_id.hex()}: name it with --elf or its release with --release')
        return 1
    if names.missing:
        ctx.say(names.missing)
    return 0


def crash(ctx, a):
    if a.clear and (a.file or a.area):
        raise Stop('--clear needs a device: --port, --cmd or --emu')
    if ctx.dry:
        return 0
    if a.area:
        try:
            with open(a.area, 'rb') as f:
                return show(ctx, a, from_dump(f.read()))
        except OSError as e:
            raise Stop(f'{a.area}: {e.strerror}') from None
        except ValueError as e:
            raise Stop(f'{a.area}: {e}', 1) from None
    with FileLink(a.file) if a.file else open_link(ctx, a) as device:
        data, age = from_console(device) if a.file else from_device(device)
        try:
            if data is None:
                raise ValueError('some of its lines are missing')
            r = Record(data, age)
        except ValueError as e:
            raise Stop(f'{device.name}: the crash record is damaged: {e}', 1) from None
        status = show(ctx, a, r)
        if a.clear:                                                 # only now: the record has been here, whole and checked
            # 이제야 기록 전체를 받아 검사를 마쳤다.
            device.write(b'\x03crash clear\r')
            known = has_record(device)
            if known is None or known[0] != 0:
                raise Stop(f'{device.name}: "crash clear" has not removed the record', 1)
            ctx.say('the record is removed from the device')
    return status

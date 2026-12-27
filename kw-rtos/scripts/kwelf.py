"""kwelf: the ELF32 little-endian subset that the build tools read (standard library only)."""
import functools
import json
import os
import struct

SHT_PROGBITS, SHT_SYMTAB, SHT_NOBITS = 1, 2, 8
SHT_RELA, SHT_REL = 4, 9
SHN_UNDEF, SHN_ABS = 0, 0xFFF1
SHF_WRITE, SHF_ALLOC, SHF_EXECINSTR = 1, 2, 4
PT_LOAD, ET_REL, EM_ARM, EM_RISCV = 1, 1, 40, 243
STB_WEAK, STT_FUNC, STT_OBJECT = 2, 2, 1


class ElfError(Exception):
    pass


def reads_file(method):
    """A damaged file ends in ElfError, never in the exception of the access that went wrong."""
    @functools.wraps(method)
    def wrapper(self, *args):
        try:
            return method(self, *args)
        except (struct.error, IndexError, ValueError) as e:
            raise ElfError(f'{self.path}: damaged ELF file ({e})') from None
    return wrapper


class Section:
    __slots__ = ('index', 'name', 'type', 'flags', 'addr', 'offset', 'size', 'link', 'info', 'align', 'entsize', 'lma')

    @property
    def stored(self):
        """Occupies bytes of the load image."""
        return bool(self.flags & SHF_ALLOC) and self.type != SHT_NOBITS and self.size > 0


class Symbol:
    __slots__ = ('name', 'value', 'size', 'type', 'bind', 'other', 'shndx')


class Elf:
    """path, type, machine, entry, flags, segments (tuples of the 8 header words), sections, symbols."""

    @reads_file
    def __init__(self, path, data=None):
        """`data`: the bytes of the file; `path` then only names them in messages."""
        self.path = str(path)
        if data is None:
            with open(path, 'rb') as f:
                data = f.read()
        self.data = d = data
        if len(d) < 52 or d[:4] != b'\x7fELF':
            raise ElfError(f'{path}: not an ELF file')
        if d[4] != 1 or d[5] != 1:
            raise ElfError(f'{path}: not a 32-bit little-endian ELF file')
        (self.type, self.machine, _, self.entry, phoff, shoff, self.flags, _, phentsize, phnum, shentsize, shnum,
         shstrndx) = struct.unpack_from('<HHIIIIIHHHHHH', d, 16)
        if shoff == 0 or shnum == 0:
            raise ElfError(f'{path}: no section table')
        if shoff + shnum * shentsize > len(d) or phoff + phnum * phentsize > len(d):
            raise ElfError(f'{path}: truncated')
        self.segments = [struct.unpack_from('<8I', d, phoff + i * phentsize) for i in range(phnum)]
        raw = [struct.unpack_from('<10I', d, shoff + i * shentsize) for i in range(shnum)]
        self.sections = []
        for i, r in enumerate(raw):
            s = Section()
            s.index, s.name = i, self._text(raw[shstrndx][4], r[0])
            _, s.type, s.flags, s.addr, s.offset, s.size, s.link, s.info, s.align, s.entsize = r
            if s.type != SHT_NOBITS and s.offset + s.size > len(d):
                raise ElfError(f'{path}: section {s.name} is truncated')
            s.lma = s.addr
            if s.stored:
                for kind, offset, _, paddr, filesz, _, _, _ in self.segments:
                    if kind == PT_LOAD and offset <= s.offset < offset + filesz:
                        s.lma = paddr + s.offset - offset
            self.sections.append(s)
        self.symbols = []
        for table in self.sections:
            if table.type != SHT_SYMTAB:
                continue
            strings = self.sections[table.link].offset
            for at in range(table.offset, table.offset + table.size, 16):
                y = Symbol()
                name, y.value, y.size, info, y.other, y.shndx = struct.unpack_from('<IIIBBH', d, at)
                y.name, y.type, y.bind = self._text(strings, name), info & 15, info >> 4
                self.symbols.append(y)

    def _text(self, table, index):
        start = table + index
        return self.data[start:self.data.index(b'\0', start)].decode('latin-1')

    def contents(self, section):
        return b'' if section.type == SHT_NOBITS else self.data[section.offset:section.offset + section.size]

    def symbol(self, name):
        """Value of a defined symbol, or None."""
        return next((y.value for y in self.symbols if y.name == name and y.shndx != SHN_UNDEF), None)

    def load_range(self):
        """[lowest load address, one past the highest) of everything that is stored; (0, 0) if nothing is."""
        stored = sorted((s.lma, s.lma + s.size, s.name) for s in self.sections if s.stored)
        for (_, end, a), (start, _, b) in zip(stored, stored[1:]):
            if start < end:
                raise ElfError(f'{self.path}: load addresses of {a} and {b} overlap')
        return (stored[0][0], max(e for _, e, _ in stored)) if stored else (0, 0)

    @reads_file
    def relocations(self):
        """[(target Section, r_offset, type, Symbol, addend or None)] of every SHT_REL / SHT_RELA record; the addend is
        None for SHT_REL (it is in the place)."""
        found = []
        for s in self.sections:
            if s.type in (SHT_REL, SHT_RELA):
                step = 12 if s.type == SHT_RELA else 8
                if s.size % step:
                    raise ValueError(f'{s.name}: size {s.size}')
                for at in range(s.offset, s.offset + s.size, step):
                    offset, info = struct.unpack_from('<II', self.data, at)
                    addend = struct.unpack_from('<i', self.data, at + 8)[0] if s.type == SHT_RELA else None
                    found.append((self.sections[s.info], offset, info & 0xFF, self.symbols[info >> 8], addend))
        return found

    @reads_file
    def attributes(self):
        """File-scope ARM build attributes {tag: value}, or None without .ARM.attributes."""
        section = next((s for s in self.sections if s.name == '.ARM.attributes'), None)
        if section is None:
            return None
        d, found = self.contents(section), {}

        def uleb(i):
            value = shift = 0
            while True:
                byte = d[i]
                i += 1
                value |= (byte & 0x7F) << shift
                shift += 7
                if not byte & 0x80:
                    return value, i

        i = 1                                               # d[0] is the format version 'A'
                                                            # d[0]은 형식 버전 'A'다.
        while i < len(d):
            end = i + struct.unpack_from('<I', d, i)[0]     # a length counts itself: one that is too small never ends
                                                            # 길이에 길이 필드 자체도 포함한다. 너무 작으면 끝나지 않는다.
            if not i + 4 < end <= len(d):
                raise ValueError('.ARM.attributes: length of a vendor part')
            j = d.index(b'\0', i + 4) + 1
            vendor = d[i + 4:j - 1]
            while j < end:
                scope, stop = d[j], j + struct.unpack_from('<I', d, j + 1)[0]
                k = j + 5
                if not k <= stop <= end:
                    raise ValueError('.ARM.attributes: length of a scope')
                while vendor == b'aeabi' and scope == 1 and k < stop:       # Tag_File
                    # Tag_File 태그
                    tag, k = uleb(k)
                    if tag == 32:                           # Tag_compatibility: a number, then a string
                                                            # Tag_compatibility는 숫자 다음에 문자열이 온다.
                        _, k = uleb(k)
                    if tag in (4, 5, 32, 65, 67):           # values that are strings
                                                            # 문자열인 값
                        zero = d.index(b'\0', k)
                        found[tag], k = d[k:zero].decode('latin-1'), zero + 1
                    else:
                        found[tag], k = uleb(k)
                j = stop
            i = end
        return found


def read_archive(path):
    """[(member name, Elf)] of the ELF members of a GNU ar archive."""
    with open(path, 'rb') as f:
        d = f.read()
    if d[:8] != b'!<arch>\n':
        raise ElfError(f'{path}: not an archive')
    found, names, at = [], b'', 8
    while at < len(d):
        name, size = d[at:at + 16].rstrip(), d[at + 48:at + 58].rstrip()
        if d[at + 58:at + 60] != b'`\n' or not size.isdigit() or at + 60 + int(size) > len(d):
            raise ElfError(f'{path}: damaged archive (member at byte {at})')
        body = d[at + 60:at + 60 + int(size)]
        at += 60 + len(body) + (len(body) & 1)              # members start at even offsets
                                                            # 멤버는 짝수 오프셋에서 시작한다.
        if name == b'//':                                   # the names that are too long for the field
                                                            # 필드에 다 들어가지 않는 긴 이름
            names = body
        elif name[:1] == b'/' and name[1:].isdigit():
            name = names[int(name[1:]):].split(b'\n')[0]
        if body[:4] == b'\x7fELF':
            name = name.rstrip(b'/').decode('latin-1')
            found.append((name, Elf(f'{path}({name})', body)))
    return found


def write_report(path, text):
    """A report exists only when its check passed: delete it first (remove_report), write it last."""
    tmp = f'{path}.tmp{os.getpid()}'
    with open(tmp, 'w', encoding='utf-8') as f:
        f.write(text if isinstance(text, str) else json.dumps(text, indent=1) + '\n')
    os.replace(tmp, path)


def remove_report(path):
    if path and os.path.exists(path):
        os.unlink(path)

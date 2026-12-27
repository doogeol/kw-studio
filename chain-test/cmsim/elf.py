"""Minimal reader of 32-bit little-endian ELF files: loadable contents and the symbol table."""
import bisect
import struct

from .errors import EmuError

ET_REL, PT_LOAD, SHT_SYMTAB, SHT_NOBITS, SHF_ALLOC = 1, 1, 2, 8, 2
STT_SECTION, STT_FILE = 3, 4


class Elf:
    """Attributes: path, entry, relocatable, symbols (name -> value), sizes (name -> size in bytes), alignments (name ->
    alignment of the section of the file that holds it, 0 without one).

    Symbol values are returned as the ELF has them: the value of a Thumb function has bit 0 set.  A name that several
    static symbols share is not in 'symbols'; symbol() raises an error for it.
    """

    def __init__(self, path):
        self.path = str(path)
        with open(path, 'rb') as file:
            data = file.read()
        if data[:6] != b'\x7fELF\x01\x01':
            raise EmuError(f"{path}: not a 32-bit little-endian ELF file")
        self.relocatable = struct.unpack_from('<H', data, 16)[0] == ET_REL
        self.entry, phoff, shoff, _, _, phentsize, phnum, shentsize, shnum, _ = \
            struct.unpack_from('<IIIIHHHHHH', data, 24)
        sections = [struct.unpack_from('<10I', data, shoff + i * shentsize) for i in range(shnum)]
        segments = [struct.unpack_from('<5I', data, phoff + i * phentsize) for i in range(phnum)]
        self._chunks = []                         # (load address, bytes)
                                                  # (로드 주소, 바이트)
        for _, kind, flags, addr, offset, size, *_ in sections:
            if flags & SHF_ALLOC and kind != SHT_NOBITS and size:
                for segment, start, _, paddr, length in segments:             # the segment has the load address
                    # 세그먼트에 로드 주소가 있다.
                    if segment == PT_LOAD and start <= offset < start + length:
                        addr = paddr + offset - start
                self._chunks.append((addr, data[offset:offset + size]))
        if not sections:                          # stripped of its section table: whole segments
                                                  # 섹션 테이블이 제거돼 세그먼트 전체를 쓴다.
            self._chunks = [(paddr, data[start:start + length]) for segment, start, _, paddr, length in segments
                            if segment == PT_LOAD and length]
        self.symbols, self.sizes, self.alignments, self._ambiguous, located = {}, {}, {}, {}, []
        for _, kind, _, _, offset, size, link, *_ in sections:
            if kind != SHT_SYMTAB:
                continue
            strings = sections[link][4]
            for at in range(offset, offset + size, 16):
                name, value, length, info, _, shndx = struct.unpack_from('<IIIBBH', data, at)
                name = data[strings + name:data.index(b'\0', strings + name)].decode('latin-1')
                if name and not name.startswith('$') and info & 15 not in (STT_SECTION, STT_FILE) and shndx:
                    if info >> 4:                 # not local: it hides the static ones, which come first in the table
                                                  # 지역 심볼이 아니므로 표 앞에 나오는 정적 심볼을 가린다.
                        self._ambiguous.pop(name, None)
                    elif self.symbols.get(name, value) != value:
                        self._ambiguous.setdefault(name, {self.symbols[name]}).add(value)
                    self.symbols[name], self.sizes[name] = value, length
                    self.alignments[name] = sections[shndx][8] if shndx < shnum else 0
                    if shndx < 0xFF00:            # defined in a section: usable to describe an address
                                                  # 섹션에 정의돼 있어 주소 설명에 쓸 수 있다.
                        located.append((value & ~1 if info & 15 == 2 else value, name, length))
        for name in self._ambiguous:
            del self.symbols[name], self.sizes[name], self.alignments[name]
        self._located = sorted(located)
        self._addresses = [addr for addr, _, _ in self._located]

    def symbol(self, name):
        """Value of a symbol, or None."""
        if name in self._ambiguous:
            raise EmuError(f"{self.path}: there are several static symbols {name!r}, at "
                           f"{', '.join(map(hex, sorted(self._ambiguous[name])))}")
        return self.symbols.get(name)

    def loadable(self):
        """(address, bytes) of what a flash programmer would write: the contents of the allocated sections, at
        their load addresses.  .bss has no contents; clearing it is the job of the start-up code."""
        if self.relocatable:
            raise EmuError(f"{self.path}: a relocatable file has no addresses yet; link it first")
        return self._chunks

    def symbol_at(self, addr):
        """(name, offset) of the nearest symbol at or below addr, or None if addr is not near any."""
        i = bisect.bisect_right(self._addresses, addr) - 1
        if i < 0:
            return None
        start, name, size = self._located[i]
        return (name, addr - start) if addr - start < max(size, 0x1000) else None

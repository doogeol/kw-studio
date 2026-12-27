"""The memory bus: RAM and ROM in bytearrays (little endian), devices through functions.

Fast path: every 256-byte page that lies completely inside a memory has an entry in a page dictionary with ready-made
byte, halfword and word views, so an ordinary access costs two subscripts.  Everything else takes the slow path:
devices, the system control space, pages that a memory covers only in part, RAM pages that hold decoded instructions
(a write there may have to drop some), and all faults.
"""
import sys

if sys.byteorder != 'little':                   # the halfword and word views have the byte order of the build machine
                                                # 하프워드와 워드 뷰는 빌드 머신의 바이트 순서를 따른다.
    raise ImportError('kwemu needs a little-endian machine')

PAGE = 8                                        # log2 of the page size
                                                # 페이지 크기의 log2 값
SCS_BASE, SCS_END = 0xE000E000, 0xE000F000      # system control space
                                                # 시스템 제어 공간


class Fault(Exception):
    """The instruction being executed causes a HardFault: bus error, unaligned access, undefined instruction."""


class SimError(Exception):
    """The simulation cannot go on: lockup, UNPREDICTABLE or unmodelled behaviour, wrong use of a device or of this
    package.  The text holds the registers and the last instructions."""


class Region:
    """One mapped address range: memory (data is a bytearray) or a device (data is None)."""
    __slots__ = ('base', 'end', 'data', 'rom', 'read', 'write')

    def __init__(self, base, size, data=None, rom=False, read=None, write=None):
        self.base, self.end, self.data, self.rom, self.read, self.write = base, base + size, data, rom, read, write


class Bus:
    def __init__(self, scs_read, scs_write, code_written):
        """scs_read(addr, size), scs_write(addr, size, value): the system control space.
        code_written(addr, size): a write hit a page that holds decoded instructions."""
        self.regions = []
        self.found = {}                         # address -> region of the device registers used so far
                                                # 주소별로 지금까지 사용한 장치 레지스터 영역
        self.rpages = {}                        # page number -> (byte, halfword, word) views of a readable page
                                                # 페이지 번호별로 읽을 수 있는 페이지의 (바이트, 하프워드, 워드) 뷰
        self.wpages = {}                        # the same, only for RAM pages without decoded instructions
                                                # 위와 같되 디코딩한 명령어가 없는 RAM 페이지만 해당한다.
        self.code_pages = set()
        self.code_written = code_written
        self._make_accessors(scs_read, scs_write)

    def map(self, region):
        if region.base < 0 or region.end > 1 << 32 or region.end <= region.base:
            raise SimError(f'bad region {region.base:#x}..{region.end:#x}')
        for other in self.regions + [Region(SCS_BASE, SCS_END - SCS_BASE)]:
            if region.base < other.end and other.base < region.end:
                raise SimError(f'region {region.base:#010x}..{region.end:#010x} overlaps '
                               f'{other.base:#010x}..{other.end:#010x}')
        self.regions.append(region)
        self.found.clear()
        if region.data is not None:
            view = memoryview(region.data)
            for page in range(-(-region.base >> PAGE), region.end >> PAGE):
                offset = (page << PAGE) - region.base
                page_view = view[offset:offset + (1 << PAGE)]
                views = self.rpages[page] = (page_view, page_view.cast('H'), page_view.cast('I'))
                if not region.rom:
                    self.wpages[page] = views

    def find(self, addr):
        try:
            return self.found[addr]
        except KeyError:
            region = next((r for r in self.regions if r.base <= addr < r.end), None)
            if region is not None and region.data is None:      # only device registers: they are few and polled
                                                                # 장치 레지스터만 해당한다. 수가 적고 폴링으로 접근한다.
                self.found[addr] = region
            return region

    def mark_code(self, addr):
        """The page of addr holds decoded instructions from now on: writes to it take the slow path."""
        page = addr >> PAGE
        if page not in self.code_pages:
            self.code_pages.add(page)
            self.wpages.pop(page, None)

    def unmark_code(self, page):
        self.code_pages.discard(page)
        region = self.find(page << PAGE)
        if region is not None and not region.rom and page in self.rpages:
            self.wpages[page] = self.rpages[page]

    def fetch(self, addr):
        """One halfword of an instruction; only RAM and ROM can be executed."""
        region = self.find(addr)
        if region is None or region.data is None or addr + 2 > region.end:
            raise Fault(f'instruction fetch from {addr:#010x}, where no memory is')
        offset = addr - region.base
        return region.data[offset] | region.data[offset + 1] << 8

    def _memory(self, addr, size):
        region = self.find(addr)
        if region is None or region.data is None or addr + size > region.end:
            raise SimError(f'{addr:#010x}..{addr + size:#010x} is not inside one memory')
        return region.data, addr - region.base

    def peek(self, addr, size):
        """Read by the test, not by the CPU."""
        data, offset = self._memory(addr, size)
        return bytes(data[offset:offset + size])

    def poke(self, addr, data):
        """Write by the test, to RAM or ROM."""
        memory, offset = self._memory(addr, len(data))
        memory[offset:offset + len(data)] = data
        if data and not self.code_pages.isdisjoint(range(addr >> PAGE, (addr + len(data) - 1 >> PAGE) + 1)):
            self.code_written(addr, len(data))

    def _make_accessors(self, scs_read, scs_write):
        """read8 .. write32 for the CPU.  Addresses are 0..2**32-1; an unaligned access is a Fault on a Cortex-M0."""
        rget, wget, find, code_pages = self.rpages.get, self.wpages.get, self.find, self.code_pages

        def slow_read(addr, size):
            if SCS_BASE <= addr < SCS_END:
                return scs_read(addr, size)
            region = find(addr)
            if region is None or addr + size > region.end:
                raise Fault(f'read of unmapped address {addr:#010x}')
            if region.data is None:
                return region.read(addr, size) & (1 << 8 * size) - 1
            offset = addr - region.base
            return int.from_bytes(region.data[offset:offset + size], 'little')

        def slow_write(addr, size, value):
            if SCS_BASE <= addr < SCS_END:
                scs_write(addr, size, value)
                return
            region = find(addr)
            if region is None or addr + size > region.end:
                raise Fault(f'write to unmapped address {addr:#010x}')
            if region.data is None:
                region.write(addr, size, value)
            elif region.rom:
                raise Fault(f'write to ROM at {addr:#010x}')
            else:
                offset = addr - region.base
                region.data[offset:offset + size] = value.to_bytes(size, 'little')
                if addr >> PAGE in code_pages:
                    self.code_written(addr, size)

        def read8(addr):
            views = rget(addr >> PAGE)
            return views[0][addr & 255] if views else slow_read(addr, 1)

        def read16(addr):
            if addr & 1:
                raise Fault(f'unaligned halfword read at {addr:#010x}')
            views = rget(addr >> PAGE)
            return views[1][(addr & 255) >> 1] if views else slow_read(addr, 2)

        def read32(addr):
            if addr & 3:
                raise Fault(f'unaligned word read at {addr:#010x}')
            views = rget(addr >> PAGE)
            return views[2][(addr & 255) >> 2] if views else slow_read(addr, 4)

        def write8(addr, value):
            views = wget(addr >> PAGE)
            if views:
                views[0][addr & 255] = value & 0xFF
            else:
                slow_write(addr, 1, value & 0xFF)

        def write16(addr, value):
            if addr & 1:
                raise Fault(f'unaligned halfword write at {addr:#010x}')
            views = wget(addr >> PAGE)
            if views:
                views[1][(addr & 255) >> 1] = value & 0xFFFF
            else:
                slow_write(addr, 2, value & 0xFFFF)

        def write32(addr, value):
            if addr & 3:
                raise Fault(f'unaligned word write at {addr:#010x}')
            views = wget(addr >> PAGE)
            if views:
                views[2][(addr & 255) >> 2] = value
            else:
                slow_write(addr, 4, value)

        self.read8, self.read16, self.read32 = read8, read16, read32
        self.write8, self.write16, self.write32 = write8, write16, write32

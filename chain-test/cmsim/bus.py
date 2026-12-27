"""Memory bus shared by all cores: RAM and ROM backed by bytearray (little endian), MMIO by callbacks.

Fast path: every 256-byte page that lies completely inside a RAM or ROM region has an entry in a page
dict holding ready-made byte / halfword / word views of that page, so an ordinary access costs two
subscripts.  Everything else takes the slow path: MMIO, the per-core system control space, pages only
partly covered by a region, RAM pages that hold decoded instructions (a write to them may have to
invalidate the decode caches), and all faults.
"""
import sys

from .errors import EmuError, Fault

if sys.byteorder != 'little':                     # the halfword / word views use the host byte order
                                                  # 하프워드와 워드 뷰는 호스트 바이트 순서를 쓴다.
    raise ImportError("cmsim needs a little-endian host")

PAGE = 8                                          # log2 of the lookup page size
                                                  # 조회 페이지 크기의 log2
SCS_BASE, SCS_END = 0xE000E000, 0xE000F000        # system control space, private to each core
                                                  # 코어별 전용 시스템 제어 공간


class Region:
    """One mapped address range: memory (data is a bytearray) or MMIO (data is None)."""
    __slots__ = ('base', 'end', 'data', 'rom', 'read', 'write')

    def __init__(self, base, size, data=None, rom=False, read=None, write=None):
        self.base, self.end, self.data, self.rom, self.read, self.write = base, base + size, data, rom, read, write


class Bus:
    def __init__(self):
        self.regions = []
        self.rpages = {}             # page number -> (byte, halfword, word) views of a readable memory page
                                     # 페이지 번호별로 읽을 수 있는 메모리 페이지의 바이트, 하프워드, 워드 뷰를 둔다.
        self.wpages = {}             # the same views, only for RAM pages that hold no decoded instructions
                                     # 같은 뷰를 디코딩한 명령이 없는 RAM 페이지에만 둔다.
        self.code_pages = set()      # pages that hold decoded instructions
                                     # 디코딩한 명령이 있는 페이지
        self.code_written = None     # callback(addr, size): a write hit such a page
                                     # 이런 페이지에 쓰면 callback(addr, size)을 호출한다.
        self.monitor = None          # the GlobalMonitor of the machine, if it has one (ARMv7-M)
                                     # 머신에 GlobalMonitor가 있으면 그 객체를 쓴다(ARMv7-M).
        self.watched = set()         # pages it wants to see the writes to: they stay out of wpages
                                     # 쓰기를 감시할 페이지는 wpages에 넣지 않는다.
        self.caller = None           # core that is in the middle of an instruction while host code (a device callback
                                     # or a hook) runs, or None; that core cannot be reset or moved, see Cpu
                                     # 호스트 코드(장치 콜백이나 훅)가 실행되는 동안 명령을 처리 중이던 코어나 None이다. 해당
                                     # 코어를 리셋하거나 옮기면 안 된다(Cpu 참조).

    def map(self, region):
        if region.base < 0 or region.end > 1 << 32 or region.end <= region.base:
            raise EmuError(f"bad region {region.base:#x}..{region.end:#x}")
        for other in self.regions + [Region(SCS_BASE, SCS_END - SCS_BASE)]:
            if region.base < other.end and other.base < region.end:
                raise EmuError(f"region {region.base:#010x}..{region.end:#010x} overlaps "
                               f"{other.base:#010x}..{other.end:#010x}")
        self.regions.append(region)
        if region.data is not None:
            view = memoryview(region.data)
            for page in range(-(-region.base >> PAGE), region.end >> PAGE):
                offset = (page << PAGE) - region.base
                page_view = view[offset:offset + (1 << PAGE)]
                views = self.rpages[page] = (page_view, page_view.cast('H'), page_view.cast('I'))
                if not region.rom:
                    self.wpages[page] = views

    def find(self, addr):
        for region in self.regions:
            if region.base <= addr < region.end:
                return region
        return None

    def mark_code(self, addr):
        """Remember that the page of 'addr' holds decoded code: writes to it must take the slow path."""
        page = addr >> PAGE
        if page not in self.code_pages:
            self.code_pages.add(page)
            self.wpages.pop(page, None)

    def unmark_code(self, page):
        self.code_pages.discard(page)
        region = self.find(page << PAGE)
        if region is not None and not region.rom and page in self.rpages and page not in self.watched:
            self.wpages[page] = self.rpages[page]

    def watch(self, page):
        """Make every write to this page take the slow path from now on."""
        self.watched.add(page)
        self.wpages.pop(page, None)

    def fetch(self, addr):
        """Read one instruction halfword; only RAM and ROM are executable."""
        try:
            return self.rpages[addr >> PAGE][1][(addr & 255) >> 1]
        except KeyError:
            region = self.find(addr)
            if region is None or region.data is None or addr + 2 > region.end:
                raise Fault(f"instruction fetch from unmapped address {addr:#010x}") from None
            offset = addr - region.base
            return region.data[offset] | region.data[offset + 1] << 8

    def _memory(self, addr, size):
        region = self.find(addr)
        if region is None or region.data is None or addr + size > region.end:
            raise EmuError(f"{addr:#010x}..{addr + size:#010x} is not inside one RAM/ROM region")
        return region.data, addr - region.base

    def peek(self, addr, size):
        """Host-side read of RAM/ROM contents."""
        data, offset = self._memory(addr, size)
        return bytes(data[offset:offset + size])

    def poke(self, addr, data):
        """Host-side (loader) write to RAM or ROM; drops decoded instructions in the written range."""
        memory, offset = self._memory(addr, len(data))
        memory[offset:offset + len(data)] = data
        if self.monitor:
            self.monitor.written(addr, len(data))
        if data and not self.code_pages.isdisjoint(range(addr >> PAGE, (addr + len(data) - 1 >> PAGE) + 1)):
            self.code_written(addr, len(data))

    def slow_accessors(self, core, scs_read, scs_write):
        """(read(addr, size), write(addr, size, value)) of one core for everything that is not in a page of plain memory.
        The address is aligned.  MMIO callbacks get the absolute address and the core index; they may raise Fault, too."""
        find, code_pages = self.find, self.code_pages

        def slow_read(addr, size):
            if SCS_BASE <= addr < SCS_END:
                return scs_read(addr, size)
            region = find(addr)
            if region is None or addr + size > region.end:
                raise Fault(f"read of unmapped address {addr:#010x}")
            if region.data is None:
                if not region.read:
                    return 0
                self.caller = core
                try:
                    return (region.read(addr, size, core) or 0) & (1 << 8 * size) - 1
                finally:
                    self.caller = None
            offset = addr - region.base
            return int.from_bytes(region.data[offset:offset + size], 'little')

        def slow_write(addr, size, value):
            if SCS_BASE <= addr < SCS_END:
                scs_write(addr, size, value)
                return
            region = find(addr)
            if region is None or addr + size > region.end:
                raise Fault(f"write to unmapped address {addr:#010x}")
            if region.data is None:
                if region.write:
                    self.caller = core
                    try:
                        region.write(addr, size, value, core)
                    finally:
                        self.caller = None
            elif region.rom:
                raise Fault(f"write to ROM at {addr:#010x}")
            else:
                offset = addr - region.base
                region.data[offset:offset + size] = value.to_bytes(size, 'little')
                if addr >> PAGE in code_pages:
                    self.code_written(addr, size)

        return slow_read, slow_write

    def accessors(self, core, scs_read, scs_write):
        """Build the access functions of one core: (read8, read16, read32, write8, write16, write32).

        Addresses must be in 0..2**32-1.  An unaligned halfword or word access raises Fault, like every
        access the bus cannot serve.
        """
        rpages, wpages = self.rpages, self.wpages
        slow_read, slow_write = self.slow_accessors(core, scs_read, scs_write)

        def read8(addr):
            try:
                return rpages[addr >> PAGE][0][addr & 255]
            except KeyError:
                return slow_read(addr, 1)

        def read16(addr):
            if addr & 1:
                raise Fault(f"unaligned halfword read at {addr:#010x}")
            try:
                return rpages[addr >> PAGE][1][(addr & 255) >> 1]
            except KeyError:
                return slow_read(addr, 2)

        def read32(addr):
            if addr & 3:
                raise Fault(f"unaligned word read at {addr:#010x}")
            try:
                return rpages[addr >> PAGE][2][(addr & 255) >> 2]
            except KeyError:
                return slow_read(addr, 4)

        def write8(addr, value):
            try:
                wpages[addr >> PAGE][0][addr & 255] = value & 0xFF
            except KeyError:
                slow_write(addr, 1, value & 0xFF)

        def write16(addr, value):
            if addr & 1:
                raise Fault(f"unaligned halfword write at {addr:#010x}")
            try:
                wpages[addr >> PAGE][1][(addr & 255) >> 1] = value & 0xFFFF
            except KeyError:
                slow_write(addr, 2, value & 0xFFFF)

        def write32(addr, value):
            if addr & 3:
                raise Fault(f"unaligned word write at {addr:#010x}")
            try:
                wpages[addr >> PAGE][2][(addr & 255) >> 2] = value
            except KeyError:
                slow_write(addr, 4, value)

        return read8, read16, read32, write8, write16, write32

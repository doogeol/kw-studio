"""One Cortex-M0 on a bus: registers, HardFault, the system reset request, and the loop that runs it.

Decoded instructions are functions kept in a dictionary by their address (see thumb.py).  What is not an instruction
(a stop, a branch that cleared the T bit) happens between two instructions, when the flag 'attn' says so.

The vector table lies at address 0. With Machine(vtor=ADDRESS) the CPU has a vector base register that holds ADDRESS after
reset. A Cortex-M0 has none; the later cores do, and code that uses it needs no other instructions.
"""
from collections import deque

from .bus import PAGE, Bus, Fault, Region, SimError
from .thumb import REG, make_decoder

M = 0xFFFFFFFF
HARDFAULT, ENTRY_CYCLES = 3, 16
CALL_RETURN = 0xDEADBEEE                        # where a function started by call() returns to; no memory is there
                                                # call()이 시작한 함수가 돌아올 위치다. 그곳에는 메모리가 없다.


class _Arrived(Exception):
    """The CPU is about to execute the instruction at the address given to run()."""


class Machine:
    def __init__(self, vtor=None):
        self.vtor = vtor                        # None: no such register
                                                # None이면 해당 레지스터가 없다.
        self.bus = Bus(self._scs_read, self._scs_write, self._code_written)
        self.regs = [0] * 16                    # r0..r12, SP, LR, PC (the address of the next instruction)
                                                # r0..r12, SP, LR, PC(다음 명령어 주소)
        self.flags = [0, 0, 0, 0]               # N, Z, C, V
                                                # N, Z, C, V 플래그
        self.thumb, self.ipsr, self.primask, self.control = 1, 0, 0, 0
        self.cycles = 0
        self.sp_min = M                         # lowest stack pointer since start() or call()
                                                # start() 또는 call() 이후 스택 포인터 최솟값
        self.faults = []                        # (reason, pc) of every HardFault
                                                # 각 HardFault의 (원인, pc)
        self.symbols = {}                       # name -> address, for the texts of errors
                                                # 오류 메시지에 쓸 이름별 주소
        self.attn = False
        self._stop = self._stop_at = None
        self._code = {}
        self._hist = deque(maxlen=16)
        self._decode = make_decoder(self)

    # ---- memory ----
    # 메모리

    def map_ram(self, base, size, fill=0):
        self.bus.map(Region(base, size, bytearray([fill]) * size))

    def map_rom(self, base, data):
        self.bus.map(Region(base, len(data), bytearray(data), rom=True))

    def map_mmio(self, base, size, read, write):
        """read(addr, size) -> value, write(addr, size, value); addr is the whole address, size 1, 2 or 4."""
        self.bus.map(Region(base, size, read=read, write=write))

    def peek(self, addr, size):
        return self.bus.peek(addr, size)

    def poke(self, addr, data):
        self.bus.poke(addr, bytes(data))

    def word(self, addr):
        return int.from_bytes(self.bus.peek(addr, 4), 'little')

    def _code_written(self, addr, size):
        """Drops the decoded instructions a write overlaps.  If there were any, code was replaced: the whole page is
        forgotten and becomes plain, fast RAM again."""
        if self._forget(addr, addr + size):
            for page in range(addr >> PAGE, (addr + size - 1 >> PAGE) + 1):
                self._forget(page << PAGE, page + 1 << PAGE)
                self.bus.unmark_code(page)

    def _forget(self, low, high):
        hit = False
        for pc in range((low & ~1) - 2, high, 2):       # a 32-bit instruction may begin one halfword earlier
                                                        # 32비트 명령어가 한 하프워드 앞에서 시작할 수 있다.
            if pc in self._code and pc + self._code[pc].size > low:
                del self._code[pc]
                hit = True
        return hit

    # ---- running ----
    # 실행

    def start(self, sp, pc, r0=0, r1=0):
        """Thread mode, interrupts masked; every other register holds a value that is no valid address."""
        self.regs[:] = [r0, r1] + [0xBAD00000 + i for i in range(2, 13)] + [sp & ~3, 0xBAD0000E, pc & ~1]
        self.flags[:] = 0, 0, 0, 0
        self.thumb, self.ipsr, self.primask, self.control = pc & 1, 0, 1, 0
        self.sp_min, self.attn = self.regs[13], True

    def stop(self, reason):
        """For a device: run() returns this reason after the current instruction."""
        self._stop, self.attn = reason, True

    def run(self, max_cycles, until=None):
        """'until' = the CPU is about to execute the instruction at this address, 'max_cycles', 'reset' = system reset
        request, or a reason given to stop()."""
        end = self.cycles + max_cycles
        self._stop, self._stop_at = None, None
        if until is not None:
            until &= ~1
            if self.regs[15] == until:          # already there: go on to the next arrival
                                                # 이미 도착했으므로 다음에 다시 올 때까지 진행한다.
                self._loop(self.cycles + 1)
            self._forget(until, until + 2)      # the address of the stop is never in the dictionary while it counts
                                                # 정지 주소를 검사하는 동안에는 그 주소가 사전에 없다.
            self._stop_at = until
        try:
            return self._loop(end)
        except _Arrived:
            return 'until'
        finally:
            self._stop_at = None

    def call(self, func, *args, sp, max_cycles):
        """Calls a C function with up to four word arguments on the stack at sp; returns r0."""
        self.start(sp, func | 1)
        self.regs[:len(args)] = args
        self.regs[14] = CALL_RETURN | 1
        reason = self.run(max_cycles, CALL_RETURN)
        if reason != 'until':
            raise SimError(self.report(f'call of {self.where(func)} did not return: {reason}'))
        return self.regs[0]

    def _loop(self, end):
        R, code, note = self.regs, self._code, self._hist.append
        while self.cycles < end:
            try:
                while self.cycles < end:
                    if self.attn:
                        self.attn = False
                        if self._stop is not None:
                            return self._stop
                        if not self.thumb:
                            raise Fault('execution with the T bit clear (branch to an even address)')
                    pc = R[15]
                    op = code.get(pc) or self._fetch(pc)
                    note(pc)
                    self.cycles += op.cyc + (op() or 0)
            except Fault as fault:
                self._hardfault(fault.args[0])
        return 'max_cycles' if self._stop is None else self._stop

    def _fetch(self, pc):
        if pc == self._stop_at:
            raise _Arrived
        if pc >> 29 in (2, 5, 6, 7):
            raise Fault(f'instruction fetch from {pc:#010x}, a region that is never executable')
        op = self._decode(pc)
        self.bus.mark_code(pc)
        self.bus.mark_code(pc + op.size - 2)
        self._code[pc] = op
        return op

    def _hardfault(self, reason):
        """Exception entry: 8 words on the stack, 8-byte aligned, then the handler from the vector table."""
        R = self.regs
        self.faults.append((reason, R[15]))
        if self.ipsr:
            raise SimError(self.report(f'lockup: {reason} inside the handler of HardFault'))
        sp = R[13]
        frame = sp - 32 & 0xFFFFFFF8
        n, z, c, v = self.flags
        xpsr = n << 31 | z << 30 | c << 29 | v << 28 | self.thumb << 24 | (sp & 4) << 7
        try:
            for i, value in enumerate((R[0], R[1], R[2], R[3], R[12], R[14], R[15], xpsr)):
                self.bus.write32(frame + 4 * i & M, value)
            vector = self.bus.read32((self.vtor or 0) + 4 * HARDFAULT)
        except Fault as second:
            raise SimError(self.report(f'lockup: {second} while HardFault was taken for: {reason}')) from None
        R[13], R[14], R[15] = frame, 0xFFFFFFF9, vector & 0xFFFFFFFE
        self.sp_min = min(self.sp_min, frame)
        self.ipsr, self.thumb, self.attn = HARDFAULT, vector & 1, True
        self.cycles += ENTRY_CYCLES

    # ---- what instructions need from the CPU ----
    # 명령어가 CPU에 요구하는 기능

    def bx_write_pc(self, target):
        """A branch by BX or POP that is not a plain one to an odd address."""
        if target >= 0xF0000000 and self.ipsr:
            raise self.unmodelled('return from an exception')
        self.regs[15] = target & 0xFFFFFFFE
        if not target & 1:
            self.thumb, self.attn = 0, True     # faults before the next instruction
                                                # 다음 명령 전의 fault

    def read_special(self, number):
        if number < 8:                          # the parts of xPSR; EPSR reads as zero
                                                # xPSR의 구성 요소. EPSR는 0으로 읽힌다.
            n, z, c, v = self.flags
            return (self.ipsr if number & 1 else 0) | (0 if number & 4 else n << 31 | z << 30 | c << 29 | v << 28)
        if number == 9:
            raise self.unmodelled('the process stack')
        return {8: self.regs[13], 16: self.primask, 20: self.control}[number]

    def write_special(self, number, value):
        if number < 8:
            if not number & 4:
                self.flags[:] = value >> 31 & 1, value >> 30 & 1, value >> 29 & 1, value >> 28 & 1
        elif number == 8:
            self.regs[13] = value & 0xFFFFFFFC
        elif number == 16:
            self.primask = value & 1
        elif number == 9 or value & 3:
            raise self.unmodelled('the process stack and unprivileged mode')

    def unmodelled(self, what):
        return SimError(self.report(f'{what}: kwemu does not model this'))

    def _scs_read(self, addr, size):
        if addr == 0xE000ED00 and size == 4:    # CPUID: Cortex-M0 r0p0
                                                # CPUID는 Cortex-M0 r0p0이다
            return 0x410CC200
        if addr == 0xE000ED0C and size == 4:    # AIRCR
                                                # AIRCR 레지스터
            return 0xFA050000
        if addr == 0xE000ED08 and size == 4 and self.vtor is not None:
            return self.vtor
        raise self.unmodelled(f'{size}-byte read of the system register {addr:#010x}')

    def _scs_write(self, addr, size, value):
        if addr == 0xE000ED08 and size == 4 and self.vtor is not None:
            if value & 0xFF:                    # 16 + 32 entries need 256 bytes; hardware drops the bits below
                                                # 항목 16 + 32개에 256바이트가 필요하다. 하드웨어가 그 아래 비트를 버린다.
                raise SimError(self.report(f'vector table at {value:#010x}: not a multiple of 256'))
            self.vtor = value
            return
        if addr != 0xE000ED0C or size != 4:
            raise self.unmodelled(f'{size}-byte write to the system register {addr:#010x}')
        if value == 0x05FA0004:                 # VECTKEY and SYSRESETREQ
                                                # VECTKEY와 SYSRESETREQ
            self.stop('reset')

    # ---- texts of errors ----
    # 오류 메시지

    def where(self, addr):
        below = [(value & ~1, name) for name, value in self.symbols.items() if value & ~1 <= addr]
        value, name = max(below, default=(0, '?'))
        return f'{name}+{addr - value:#x}' if addr != value else name

    def report(self, reason):
        R = self.regs
        lines = [reason]
        for row in range(0, 16, 4):
            lines.append('  ' + '  '.join(f'{REG[i]:<3} = {R[i]:08x}' for i in range(row, row + 4)))
        lines.append(f'  NZCV = {self.flags}  ipsr = {self.ipsr}  primask = {self.primask}  cycles = {self.cycles}')
        lines += [f'  HardFault at {pc:08x} ({self.where(pc)}): {text}' for text, pc in self.faults[-4:]]
        lines.append('  last instructions, oldest first:')
        for pc in self._hist:
            op = self._code.get(pc)
            lines.append(f'    {pc:08x}  {op.text if op else "?":<28} {self.where(pc)}')
        return '\n'.join(lines)

"""One ARMv6-M core: registers, exception model, private system control space, and stepping.

Execution model.  Decoded instructions are closures kept in a dict keyed by address (see thumb.py).  tick()
is one clock of the core; the machine runs instructions back to back in loops of its own.  Everything that
is not an instruction - taking a pending exception, waking from sleep, faulting on a cleared T bit - happens
at instruction boundaries in _service(), and only when the flag 'attn' says that something may have changed.
Whoever changes pending, enabled, priority, mask, mode or sleep state sets 'attn'.

Time.  'cycles' is the clock of the core and the time base of its SysTick.  In the lockstep and random
schedules it advances by one per instruction or per clock slept, and exception entry and return take no time
of their own.  In the cycle-weighted schedule it advances by the Cortex-M0 cycle count of each instruction
and of each exception entry.  SysTick is evaluated lazily from that clock.

Section numbers in comments refer to the ARMv6-M Architecture Reference Manual, DDI 0419E.
"""
from collections import deque
from collections.abc import Sequence

from .errors import EmuError, Fault
from .thumb import REG, make_decoder

M = 0xFFFFFFFF
NEVER = 1 << 62                                   # "no SysTick interrupt is scheduled"
                                                  # 예약된 SysTick 인터럽트가 없다.
CALL_RETURN = 0xDEADBEEE                          # return address used by Cpu.call()
                                                  # Cpu.call()이 쓰는 복귀 주소
NMI, HARDFAULT, SVCALL, PENDSV, SYSTICK = 2, 3, 11, 14, 15
ALWAYS_ENABLED = 1 << NMI | 1 << HARDFAULT | 1 << SVCALL | 1 << PENDSV | 1 << SYSTICK
FAULT_LEVEL = 1 << NMI | 1 << HARDFAULT           # active exceptions with a negative priority
                                                  # 우선순위가 음수인 활성 예외
EXC_NAMES = {0: 'Thread', NMI: 'NMI', HARDFAULT: 'HardFault', 4: 'MemManage', 5: 'BusFault', 6: 'UsageFault',
             SVCALL: 'SVCall', 12: 'DebugMonitor', PENDSV: 'PendSV', SYSTICK: 'SysTick'}
# MPU_RASR.AP -> (privileged, unprivileged) rights; 1 = read, 2 = write.  AP = 4 is reserved.
# MPU_RASR.AP에 따른 특권 및 비특권 접근 권한이다. 1은 읽기, 2는 쓰기다. AP = 4는 예약값이다.
AP_RIGHTS = ((0, 0), (3, 0), (3, 1), (3, 3), None, (1, 0), (1, 1), (1, 1))


def exc_name(number):
    return EXC_NAMES.get(number) or f"IRQ{number - 16}"


def default_rights(addr):
    """Access rights of the default memory map: bits 0-2 read/write/execute for privileged code, bits 3-5 the
    same for unprivileged code.  The peripheral, device and system regions are execute-never (XN)."""
    if addr >> 20 == 0xE00:
        return 0o03                               # private peripheral bus: privileged data access only
                                                  # 전용 주변 장치 버스에서는 특권 데이터 접근만 허용한다.
    return 0o33 if addr >> 29 in (2, 5, 6, 7) else 0o77


def to_word(value):
    """The 32-bit pattern of a number from outside, which may be negative."""
    if not -1 << 31 <= value <= M:
        raise EmuError(f"{value:#x} does not fit into a register (a 64-bit value takes two, the low word first)")
    return value & M


class Stop(Exception):
    """The core is about to execute the instruction at its stop address."""


class Registers(Sequence):
    """cpu.regs: r0..r15 as a list of fixed length.  Like the registers themselves it holds unsigned 32-bit numbers,
    and SP and PC have no low bits; an odd address written to the PC, such as the symbol of a function, sets the T bit.
    (The decoded instructions work on the plain list behind it.)"""

    def __init__(self, cpu):
        self._cpu = cpu

    def __len__(self):
        return 16

    def __getitem__(self, index):
        return self._cpu._regs[index]

    def __setitem__(self, index, value):
        cpu, regs = self._cpu, self._cpu._regs[:]
        regs[index] = map(to_word, value) if isinstance(index, slice) else to_word(value)
        if len(regs) != 16:
            raise EmuError(f"there are 16 registers, not {len(regs)}")
        if regs[15] & 1:
            cpu.thumb = 1
        regs[13] &= 0xFFFFFFFC
        regs[15] &= 0xFFFFFFFE
        if regs[15] != cpu._regs[15]:
            cpu._check_caller()
        cpu._regs[:] = regs

    def __eq__(self, other):
        return self._cpu._regs == other

    def __repr__(self):
        return repr(self._cpu._regs)


class Cpu:
    # What a call() that fails puts back, besides the registers and flags: the mode, the stacks and the sleep state.
    # call() 실패 시 레지스터와 플래그 외에 모드, 스택과 절전 상태도 복원한다.
    _context = ('thumb', 'ipsr', 'active', '_primask', '_control', '_other_sp', '_psp_active', 'sleeping', '_busy')
    _faults_mask = 1 << HARDFAULT                 # the exceptions that a failed call() may leave pending
                                                  # call() 실패 후 대기 상태로 남을 수 있는 예외

    def __init__(self, machine, index):
        self.machine, self.index = machine, index
        self.refill = 1 if machine.m0plus else 2  # pipeline refill cycles of a taken branch
                                                  # 분기가 일어날 때 파이프라인을 다시 채우는 사이클 수
        self.entry_cycles = 15 if machine.m0plus else 16          # of an exception entry, in the cycle-weighted schedule
            # 사이클 가중 스케줄에서 예외 진입에 걸리는 사이클 수
        self._regs = [0] * 16                     # r0..r12, the active SP, LR, PC (address of the next instruction)
                                                  # r0..r12, 현재 SP, LR, PC(다음 명령 주소)
        self._view = Registers(self)
        self.flags = [0, 0, 0, 0]                 # APSR N, Z, C, V
                                                  # APSR의 N, Z, C, V
        self.prio = [0, -3, -2, -1] + [0] * 44    # priority by exception number
                                                  # 예외 번호별 우선순위
        self.cycles = self._skew = 0              # clock; clocks that did not start an instruction
                                                  # 클록 수와 명령을 시작하지 않은 클록 수
        self._busy = self._entry_cost = 0         # cycle-weighted schedule: remaining / extra cycles
                                                  # 사이클 가중 스케줄의 남은 사이클과 추가 사이클
        self._weighted = False
        self._trace = None
        self._stops = frozenset()
        self._hist = deque(maxlen=16)             # addresses of the last executed instructions
                                                  # 최근 실행한 명령의 주소
        self._raw = machine.bus.accessors(index, self._scs_read, self._scs_write)
        self._perms = {}                          # address >> 5 -> access rights (see _permissions)
                                                  # 주소 >> 5에 해당하는 접근 권한(_permissions 참조)
        self._modes = {}                          # access mode -> (accessors, valid code, decoded, decode, ...)
                                                  # 접근 모드별 접근 함수, 유효 코드, 디코딩 결과, 디코딩 함수 등
        self._caches = []                         # every decode cache dict of this core
                                                  # 이 코어의 모든 디코딩 캐시 딕셔너리
        self.lines = 0                            # external interrupt lines that are high, by exception number: set_line()
                                                  # 예외 번호별로 신호가 high인 외부 인터럽트 라인(set_line())
        self._arrival = None                      # see watch_arrival()
                                                  # watch_arrival() 참조
        self._clear(0)

    # ---- state ------------------------------------------------------------------------------------------
    # 상태

    def _clear(self, vector_table):
        self._regs[:] = [0] * 14 + [M, 0]
        self.flags[:] = 0, 0, 0, 0
        self.thumb, self.ipsr, self._primask, self._control = 1, 0, 0, 0
        self._other_sp, self._psp_active = 0, False          # the banked stack pointer
                                                             # 뱅크별 스택 포인터
        self.pending, self.active, self.enabled = 0, 0, ALWAYS_ENABLED   # bit masks by exception number
            # 예외 번호별 비트 마스크
        self.prio[4:] = [0] * 44
        self.vtor, self.scr = vector_table, 0
        self.st_csr, self.st_rvr, self.st_cvr = 4, 0, 0      # SysTick as of clock st_t; CLKSOURCE is always 1
                                                             # 클록 st_t 시점의 SysTick이다. CLKSOURCE는 항상 1이다.
        self.st_t, self._st_fire = self.cycles, NEVER
        self.mpu_ctrl = self.mpu_rnr = 0
        self.mpu_rbar, self.mpu_rasr = [0] * 8, [0] * 8
        self._mpu_changed()
        self.sleeping, self._halted, self.event = False, False, False     # sleeping: False, 'wfi' or 'wfe'
            # 절전 상태는 False, 'wfi', 'wfe' 중 하나다.
        self.fault_reason, self._faults = None, deque(maxlen=4)           # the last fault; the last few, for report()
            # 마지막 fault와 report()용 최근 fault 몇 개
        self._busy = 0
        self.attn = True

    def reset(self, vector_table=0):
        """Reset the core: MSP and PC are loaded from the vector table.  This also releases a halted core."""
        self._check_caller()
        self._clear(vector_table)
        try:
            sp, pc = self._raw[2](vector_table), self._raw[2](vector_table + 4)
        except Fault as fault:
            raise EmuError(f"reset: {fault}", self) from None
        self._regs[13], self._regs[15], self.thumb = sp & 0xFFFFFFFC, pc & 0xFFFFFFFE, pc & 1

    def _check_caller(self):
        """Refuse a reset or a jump that the instruction this core is just executing would undo when it ends."""
        if self.machine.bus.caller == self.index:
            raise EmuError(f"core {self.index} is in the middle of an instruction: the device callback or hook that it "
                           "has called cannot reset it or set its PC.  Use machine.at(machine.steps + 1, action), or "
                           "machine.stop('sysresetreq') and an on_sysreset hook")

    @property
    def regs(self):
        """r0..r15, see Registers."""
        return self._view

    @regs.setter
    def regs(self, values):
        self._view[:] = values

    sp = property(lambda self: self._regs[13], lambda self, value: self._view.__setitem__(13, value))
    lr = property(lambda self: self._regs[14], lambda self, value: self._view.__setitem__(14, value))
    pc = property(lambda self: self._regs[15], lambda self, value: self._view.__setitem__(15, value))
    steps = property(lambda self: self.cycles - self._skew, doc="number of instructions executed")

    @property
    def xpsr(self):
        n, z, c, v = self.flags
        return n << 31 | z << 30 | c << 29 | v << 28 | self.thumb << 24 | self.ipsr

    @xpsr.setter
    def xpsr(self, value):                        # sets the flags and the T bit; IPSR is left alone
                                                  # 플래그와 T 비트를 설정하고 IPSR은 그대로 둔다.
        self.flags[:] = value >> 31 & 1, value >> 30 & 1, value >> 29 & 1, value >> 28 & 1
        self.thumb = value >> 24 & 1
        self.attn = True

    @property
    def primask(self):
        return self._primask

    @primask.setter
    def primask(self, value):
        self._primask = value & 1
        self.attn = True

    @property
    def control(self):
        return self._control

    @control.setter
    def control(self, value):                     # SPSEL is writable in thread mode only
                                                  # SPSEL은 스레드 모드에서만 쓸 수 있다.
        npriv = value & 1 if self.machine.unprivileged else 0
        self._control = npriv | (self._control & 2 if self.ipsr else value & 2)
        self._select_sp(bool(self._control & 2))
        self._set_mode()
        self.attn = True

    @property
    def halted(self):
        """A halted core executes nothing and takes no exception until halted is set to False again."""
        return self._halted

    @halted.setter
    def halted(self, value):
        self._halted = bool(value)
        self.attn = True

    def _select_sp(self, psp):
        if psp != self._psp_active:
            self._regs[13], self._other_sp, self._psp_active = self._other_sp, self._regs[13], psp

    @property
    def msp(self):
        return self._other_sp if self._psp_active else self._regs[13]

    @msp.setter
    def msp(self, value):
        if self._psp_active:
            self._other_sp = value & 0xFFFFFFFC
        else:
            self._regs[13] = value & 0xFFFFFFFC

    @property
    def psp(self):
        return self._regs[13] if self._psp_active else self._other_sp

    @psp.setter
    def psp(self, value):
        if self._psp_active:
            self._regs[13] = value & 0xFFFFFFFC
        else:
            self._other_sp = value & 0xFFFFFFFC

    def set_pending(self, irq):
        """Pend external interrupt irq (0..31).  The CMSIS numbers of the system exceptions work too:
        -14 NMI, -5 SVCall, -2 PendSV, -1 SysTick."""
        self._pend(self._irq_mask(irq))

    def clear_pending(self, irq):
        self.pending &= ~self._irq_mask(irq)

    def set_line(self, irq, level):
        """The level of an interrupt line that a device drives.  A rising line pends the interrupt; one that is still high when
        its handler returns, or when software takes the pending bit back, pends it again."""
        mask = self._irq_mask(irq)
        if not level:
            self.lines &= ~mask
        elif not self.lines & mask:
            self.lines |= mask
            if not self.active & mask:            # else at the return of the handler
                                                  # 그 외에는 핸들러에서 복귀할 때 처리한다.
                self._pend(mask)

    def watch_arrival(self, lo, hi, hook):
        """Call hook(cpu) once, when this core is about to execute its first instruction in [lo, hi)."""
        self._forget(lo, hi)                      # an instruction that is decoded already would not be seen
                                                  # 이미 디코딩한 명령은 보이지 않게 된다.
        self._arrival = lo, hi, hook

    def _arrived(self, pc):
        if self._arrival and self._arrival[0] <= pc < self._arrival[1]:
            hook, self._arrival = self._arrival[2], None
            self._hook(hook, self)

    def _irq_mask(self, irq):
        if not (0 <= irq < 32 or irq + 16 in (NMI, SVCALL, PENDSV, SYSTICK)):
            raise EmuError(f"there is no interrupt {irq}")
        return 1 << irq + 16

    def _pend(self, mask):
        if mask & ~self.pending and self.scr & 0x10:          # SCR.SEVONPEND
                                                              # SCR.SEVONPEND 비트
            self.event = True
        self.pending |= mask
        self.attn = True

    # ---- access modes: privilege and MPU ------------------------------------------------------------------
    # 접근 모드와 특권 및 MPU

    def _set_mode(self):
        """Select accessors and decode caches for the current privilege level and MPU state."""
        mpu = self.mpu_ctrl & 1 and (self.mpu_ctrl & 2 or not self.active & FAULT_LEVEL)
        key = (0 if self.ipsr or not self._control & 1 else 2) | (1 if mpu else 0)
        mode = self._modes.get(key)
        if mode is None:
            if key:                               # checked accesses; instructions are validated per MPU setup
                                                  # 접근을 검사하며 MPU 설정별로 명령을 검증한다.
                shift = 3 if key & 2 else 0
                access, code, decoded, rights = self._checked(shift), {}, {}, self._permissions
                self._caches += [code, decoded]
            else:                                 # privileged without MPU: only XN of the default map applies
                                                  # MPU 없는 특권 모드에는 기본 메모리 맵의 XN만 적용한다.
                access, code, rights, shift = self._raw, {}, default_rights, 0
                decoded = code
                self._caches.append(code)
            mode = self._modes[key] = (access, code, decoded, make_decoder(self, access, self.machine.bus.fetch),
                                       rights, 4 << shift)
        self._access, self._code, self._decoded, self._decode, self._rights, self._xbit = mode

    def _checked(self, shift):
        """The raw accessors behind a rights check, for privileged (shift 0) or unprivileged (3) code."""
        perms, lookup = self._perms, self._permissions

        def guard(access, need, what):
            def checked(addr, *value):
                rights = perms.get(addr >> 5)
                if rights is None:
                    rights = lookup(addr)
                if not rights & need:
                    raise Fault(f"{what} at {addr:#010x} is not permitted")
                return access(addr, *value)
            return checked
        return (tuple(guard(access, 1 << shift, "read") for access in self._raw[:3]) +
                tuple(guard(access, 2 << shift, "write") for access in self._raw[3:]))

    def _permissions(self, addr):
        """Access rights at addr for checked accesses, in the format of default_rights()."""
        rights = default_rights(addr)
        if self.mpu_ctrl & 1 and addr >> 20 != 0xE00:         # the MPU does not apply to the private bus
                                                              # 전용 버스에는 MPU가 적용되지 않는다.
            rights = rights & 7 if self.mpu_ctrl & 4 else 0   # PRIVDEFENA: default map for privileged code
                                                              # PRIVDEFENA는 특권 코드에 기본 메모리 맵을 쓴다.
            for region in range(7, -1, -1):                   # the highest numbered matching region wins
                                                              # 일치하는 영역 중 번호가 가장 큰 영역을 적용한다.
                rasr = self.mpu_rasr[region]
                bits = (rasr >> 1 & 31) + 1                   # log2 of the region size
                                                              # 영역 크기의 log2
                if rasr & 1 and addr >> bits == self.mpu_rbar[region] >> bits \
                        and not rasr >> 8 >> (addr >> bits - 3 & 7) & 1:      # subregion not disabled
                            # 하위 영역이 비활성화되지 않았다.
                    execute = 0 if rasr >> 28 & 1 or addr >> 29 == 7 else 4   # XN; system space is always XN
                        # XN이다. 시스템 공간은 항상 XN이다.
                    rights = 0
                    for level, data in enumerate(AP_RIGHTS[rasr >> 24 & 7]):
                        if data:
                            rights |= (data | execute) << 3 * level
                    break
        self._perms[addr >> 5] = rights
        return rights

    def _mpu_changed(self):
        self._perms.clear()
        for key, mode in self._modes.items():
            if key:
                mode[1].clear()                   # instructions must be validated again
                                                  # 명령을 다시 검증해야 한다.
        self._set_mode()

    def _fetch(self, pc):
        """Slow path of instruction fetch: validate and decode the instruction at pc."""
        if pc in self._stops:
            raise Stop
        self._arrived(pc)
        self._check_execute(pc)
        op = self._decoded.get(pc)
        if op is None:
            op = self._decode(pc)
            self.machine.bus.mark_code(pc)
            self.machine.bus.mark_code(pc + op.size - 2)
        if op.size == 4:
            self._check_execute(pc + 2)
        self._decoded[pc] = self._code[pc] = op   # only now: a refused instruction must not be cached
                                                  # 거부한 명령은 캐시에 넣으면 안 되므로 이 시점에만 넣는다.
        return op

    def _check_execute(self, addr):
        if not self._rights(addr) & self._xbit:
            raise Fault(f"instruction fetch at {addr:#010x} is not permitted")

    def _forget(self, lo, hi):
        """Drop the decoded instructions that overlap [lo, hi).  True if there were any."""
        hit, first = False, (lo & ~1) - 2         # a 32-bit instruction may start one halfword earlier
                                                  # 32비트 명령은 한 하프워드 앞에서 시작할 수도 있다.
        for cache in self._caches:
            keys = range(first, hi, 2) if hi - first < 2 * len(cache) else [k for k in cache if first <= k < hi]
            for key in keys:
                if key in cache and key + cache[key].size > lo:
                    del cache[key]
                    hit = True
        return hit

    # ---- exceptions ---------------------------------------------------------------------------------------
    # 예외

    def _base_priority(self):
        """Priority of the highest priority active exception; 256 in thread mode."""
        active, best = self.active, 256
        while active:
            low = active & -active
            best = min(best, self.prio[low.bit_length() - 1])
            active ^= low
        return best

    def _exec_priority(self):
        best = self._base_priority()
        return 0 if self._primask and best > 0 else best

    def _best_pending(self):
        """Number of the pending and enabled exception that goes first (0: none)."""
        candidates, best = self.pending & self.enabled, 0
        while candidates:
            low = candidates & -candidates
            number = low.bit_length() - 1
            if not best or self.prio[number] < self.prio[best]:
                best = number
            candidates ^= low
        return best

    def _ready(self, wfi=False):
        """Number of the pending exception that can be taken now, or 0.  For WFI PRIMASK does not count."""
        best = self._best_pending()
        return best if best and self.prio[best] < (self._base_priority() if wfi else self._exec_priority()) else 0

    def _service(self):
        """Instruction boundary work, done when 'attn' is set: wake up, take exceptions, check the T bit.
        Returns True when the core does not execute (halted or asleep)."""
        if self._halted:
            return True
        if self.sleeping:
            if not (self.pending & self.enabled or self.event) or not self._wakes():
                return True
            if self.sleeping == 'wfe':
                self.event = False
            self.sleeping = False
        while self.attn:
            self.attn = False
            number = self._ready()
            if number:
                self._enter(number)
            elif not self.thumb:
                self._fault("execution with the T bit clear (branch to an even address)")
        return False

    def _wakes(self):
        """True if a sleeping core wakes up at its next clock."""
        return self._ready(wfi=True) if self.sleeping == 'wfi' else self.event or self._ready()

    def quiet(self):
        """Number of clocks from now on in which the core certainly does nothing: 0 if it runs or is about to
        wake up, NEVER if it is halted, or asleep without a SysTick interrupt on its way."""
        if self._halted:
            return NEVER
        if not self.sleeping or self._wakes():
            return 0
        return NEVER if self._st_fire == NEVER else self._st_fire - self.cycles - 1

    def _enter(self, number):
        """Exception entry: push the 8-word frame on the current stack and vector to the handler."""
        R = self._regs
        sp = R[13]
        frame = sp - 0x20 & 0xFFFFFFF8            # 8-byte aligned: CCR.STKALIGN is always 1
                                                  # 8바이트 정렬이다. CCR.STKALIGN은 항상 1이다.
        lr = 0xFFFFFFF1 if self.ipsr else 0xFFFFFFFD if self._psp_active else 0xFFFFFFF9
        write32 = self._access[5]                 # stacking has the rights of the interrupted code
                                                  # 스택에 저장할 때 중단된 코드의 권한을 쓴다.
        try:
            for i, word in enumerate((R[0], R[1], R[2], R[3], R[12], R[14], R[15],
                                      self.xpsr | (sp & 4) << 7)):       # xPSR bit 9: SP was not aligned
                                          # xPSR 비트 9는 SP가 정렬되지 않았음을 나타낸다.
                write32(frame + 4 * i & M, word)
        except Fault as fault:                    # derived exception, B1.5.11
                                                  # 파생 예외(B1.5.11)
            if self.active & FAULT_LEVEL:
                raise EmuError(f"lockup: {fault} while stacking for {exc_name(number)}", self) from None
            self._note_fault(f"{fault} (stacking for {exc_name(number)})")
            if number == NMI:                     # the NMI has the higher priority and goes first
                                                  # NMI의 우선순위가 더 높아 먼저 실행된다.
                self.pending |= 1 << HARDFAULT
            else:                                 # the original exception stays pending
                                                  # 원래 예외는 계속 대기한다.
                number = HARDFAULT
        R[13] = frame
        self._vector_to(number, lr)

    def _vector_to(self, number, lr):
        """Start the handler of an exception; lr is the EXC_RETURN value it gets."""
        try:
            vector = self._raw[2](self.vtor + 4 * number)
        except Fault as fault:                    # derived exception, too; NMI and HardFault cannot do without a vector
                                                  # 이것도 파생 예외다. NMI와 HardFault에는 벡터가 꼭 필요하다.
            reason = f"{fault} (vector of {exc_name(number)})"
            if number <= HARDFAULT:
                raise EmuError(f"lockup: {reason}", self) from None
            self._note_fault(reason)
            self._vector_to(HARDFAULT, lr)
            return
        R = self._regs
        self._control &= 1
        self._select_sp(False)
        self.ipsr = number
        self.active |= 1 << number
        self.pending &= ~(1 << number)
        R[14], R[15], self.thumb = lr, vector & 0xFFFFFFFE, vector & 1
        self.event = True
        self._busy += self._entry_cost
        self._set_mode()
        self.attn = True

    def _exc_return(self, value):
        """Exception return: BX or POP loaded an EXC_RETURN value into the PC in handler mode."""
        R, number, kind = self._regs, self.ipsr, value & 0xF
        if value >> 4 != 0xFFFFFFF or kind not in (1, 9, 13) or not self.active >> number & 1 \
                or (kind == 1) != (self.active.bit_count() > 1):
            raise EmuError(f"UNPREDICTABLE exception return from {exc_name(number)} with EXC_RETURN "
                           f"{value:#010x} (active exceptions: {self._active_names()})", self)
        self.active &= ~(1 << number)
        self.pending |= self.lines & 1 << number
        following = self._ready()
        if following:                             # tail-chaining, B1.5.12: the frame is not popped, valid or not
                                                  # 꼬리 연결(B1.5.12)에서는 유효 여부와 관계없이 프레임을 꺼내지 않는다.
            self._vector_to(following, value)
            return
        self._control = self._control & 1 | (2 if kind == 13 else 0)
        self._select_sp(kind == 13)
        if kind != 1:
            self.ipsr = 0
        self._set_mode()                          # unstacking has the rights of the code returned to
                                                  # 스택에서 복원할 때 복귀할 코드의 권한을 쓴다.
        frame, read32 = R[13], self._access[2]
        try:
            words = [read32(frame + 4 * i & M) for i in range(8)]
        except Fault as fault:                    # B1.5.8: lockup on the main stack, else a derived HardFault
                                                  # B1.5.8에 따라 메인 스택이면 lockup, 아니면 파생 HardFault다.
            if kind != 13:
                raise EmuError(f"lockup: {fault} while unstacking", self) from None
            self._note_fault(f"{fault} (unstacking on exception return)")
            self._vector_to(HARDFAULT, value)     # the frame stays where it is
                                                  # 프레임은 제자리에 둔다.
            return
        R[0], R[1], R[2], R[3], R[12], R[14], pc, psr = words
        R[13] = (frame + 0x20 | psr >> 7 & 4) & M             # xPSR bit 9: undo the alignment padding
                                                              # xPSR 비트 9를 보고 정렬 패딩을 되돌린다.
        R[15] = pc & 0xFFFFFFFE                               # bit 0 of the stacked PC is ignored
                                                              # 스택에 저장한 PC의 비트 0은 무시한다.
        self.flags[:] = psr >> 31 & 1, psr >> 30 & 1, psr >> 29 & 1, psr >> 28 & 1
        self.thumb, self.ipsr = psr >> 24 & 1, psr & 0x3F
        if kind != 1 and self._control & 1:       # B1.5.8: an unprivileged thread cannot forge an IPSR
                                                  # B1.5.8에 따라 비특권 스레드는 IPSR을 위조할 수 없다.
            self.ipsr = 0
        if (kind == 1) != (self.ipsr != 0):
            raise EmuError(f"UNPREDICTABLE exception return: EXC_RETURN {value:#010x} with IPSR "
                           f"{self.ipsr} in the stacked xPSR", self)
        self.event = True
        self.attn = True
        if kind != 1 and self.scr & 2 and not self._ready(wfi=True):       # SCR.SLEEPONEXIT
            # SCR.SLEEPONEXIT 비트
            self.sleeping = 'wfi'

    def _active_names(self):
        return ', '.join(exc_name(n) for n in range(self.active.bit_length()) if self.active >> n & 1) or 'none'

    def _note_fault(self, reason):
        self.fault_reason = reason
        self._faults.append((self.steps, reason, self.pc, exc_name(self.ipsr)))
        if self.machine.on_fault:
            self._hook(self.machine.on_fault, self, reason)

    def _hook(self, hook, *args):
        """Call host code in the middle of an instruction."""
        self.machine.bus.caller = self.index
        try:
            return hook(*args)
        finally:
            self.machine.bus.caller = None

    def _fault(self, reason):
        """Synchronous fault of the current instruction: HardFault, or lockup when that is not possible."""
        self._note_fault(reason)
        if self.active & FAULT_LEVEL:
            raise EmuError(f"lockup: {reason} (active exceptions: {self._active_names()})", self)
        self._enter(HARDFAULT)

    # ---- instructions that need the core --------------------------------------------------------------------
    # 코어가 필요한 명령

    def _bx_write_pc(self, target):
        """BXWritePC outside the common case: exception return, or an interworking branch."""
        if target >= 0xF0000000 and self.ipsr:
            self._exc_return(target)
        else:
            self._regs[15] = target & 0xFFFFFFFE
            if not target & 1:
                self.thumb = 0                    # faults before the next instruction
                                                  # 다음 명령 전의 fault
                self.attn = True

    def _svc(self):
        reason = "SVC at a priority that does not allow SVCall"
        if self.prio[SVCALL] < self._exec_priority():
            self._pend(1 << SVCALL)
        elif self.active & FAULT_LEVEL:           # lockup
                                                  # 코어 잠김(lockup)
            raise Fault(reason)
        else:                                     # B1.5.4: a HardFault, but with the return address of an SVCall
                                                  # B1.5.4의 HardFault지만 복귀 주소는 SVCall의 것이다.
            self._note_fault(reason)
            self._pend(1 << HARDFAULT)

    def _bkpt(self, imm):
        hook = self.machine.on_bkpt
        if not (hook and self._hook(hook, self, imm)):
            raise Fault(f"BKPT #{imm} without a debugger")

    def _privileged(self):
        return self.ipsr or not self._control & 1

    def _cps(self, disable):
        if self._privileged():
            self.primask = disable

    def _mrs(self, sysm):
        if sysm < 8:                              # xPSR combinations; EPSR reads as zero
                                                  # xPSR 조합이다. EPSR은 0으로 읽힌다.
            return (self.ipsr if sysm & 1 else 0) | (0 if sysm & 4 else self.xpsr & 0xF0000000)
        if sysm == 20:
            return self._control
        if not self._privileged():
            return 0
        return self.msp if sysm == 8 else self.psp if sysm == 9 else self._primask

    def _msr(self, sysm, value):
        if sysm < 8:
            if not sysm & 4:
                self.flags[:] = value >> 31 & 1, value >> 30 & 1, value >> 29 & 1, value >> 28 & 1
        elif not self._privileged():
            pass
        elif sysm == 8:
            self.msp = value
        elif sysm == 9:
            self.psp = value
        elif sysm == 16:
            self.primask = value
        else:
            self.control = value

    def _wfi(self):
        if not self._ready(wfi=True):
            self.sleeping = 'wfi'
            self.attn = True

    def _wfe(self):
        if self.event:
            self.event = False
        elif not self._ready():
            self.sleeping = 'wfe'
            self.attn = True

    def _sev(self):
        for cpu in self.machine.cores:            # a sleeping core looks at it every clock
                                                  # 잠든 코어는 매 클록마다 확인한다.
            cpu.event = True

    # ---- system control space -------------------------------------------------------------------------------
    # 시스템 제어 공간

    def _st_sync(self):
        """Bring the lazily evaluated SysTick up to the current clock and schedule its next interrupt."""
        elapsed = self.cycles - self.st_t
        self.st_t = self.cycles
        csr, count, reload = self.st_csr, self.st_cvr, self.st_rvr
        self._st_fire = NEVER
        if csr & 1:
            first = count or reload and reload + 1            # clocks until the count next becomes zero
                                                              # 다음에 카운트가 0이 될 때까지의 클록 수
            if first and elapsed >= first:                    # it did: COUNTFLAG, interrupt, maybe wrapped
                                                              # 0이 됐다. COUNTFLAG와 인터럽트를 처리하고 값이 순환했을 수도 있다.
                count = reload - (elapsed - first - 1) % (reload + 1)
                self.st_csr = csr | 0x10000
                if csr & 2:
                    self._pend(1 << SYSTICK)
            elif count:
                count -= elapsed
            elif reload and elapsed:
                count = reload - elapsed + 1                  # reloaded on the first clock
                                                              # 첫 클록에 다시 로드했다.
            self.st_cvr = count
            first = count or reload and reload + 1
            if first and csr & 2:
                self._st_fire = self.st_t + first

    def _scs_read(self, addr, size):
        if size != 4:
            raise EmuError(f"UNPREDICTABLE: {size}-byte read of the system control space at {addr:#010x}", self)
        reg = addr & 0xFFF
        if reg == 0x010:                          # SYST_CSR; reading clears COUNTFLAG
                                                  # SYST_CSR을 읽으면 COUNTFLAG가 지워진다.
            self._st_sync()
            value, self.st_csr = self.st_csr, self.st_csr & 7
            return value
        if reg == 0x014:
            return self.st_rvr
        if reg == 0x018:
            self._st_sync()
            return self.st_cvr
        if reg == 0x01C:                          # SYST_CALIB: no reference clock, TENMS unknown
                                                  # SYST_CALIB에 기준 클록이 없고 TENMS는 알 수 없다.
            return 0x80000000
        if reg in (0x100, 0x180):                 # NVIC_ISER / ICER
                                                  # NVIC_ISER / ICER 레지스터
            return self.enabled >> 16
        if reg in (0x200, 0x280):                 # NVIC_ISPR / ICPR
                                                  # NVIC_ISPR / ICPR 레지스터
            return self.pending >> 16
        if 0x400 <= reg < 0x420:                  # NVIC_IPR0-7
                                                  # NVIC_IPR0-7 레지스터
            return sum(self.prio[reg - 0x400 + 16 + i] << 8 * i for i in range(4))
        if reg == 0xD00:                          # CPUID: Cortex-M0+ r0p1 / Cortex-M0 r0p0
                                                  # CPUID는 Cortex-M0+ r0p1 또는 Cortex-M0 r0p0이다.
            return 0x410CC601 if self.machine.m0plus else 0x410CC200
        if reg == 0xD04:                          # ICSR
                                                  # ICSR 레지스터
            pending = self.pending
            return ((pending >> NMI & 1) << 31 | (pending >> PENDSV & 1) << 28 | (pending >> SYSTICK & 1) << 26 |
                    (pending >> 16 != 0) << 22 | self._best_pending() << 12 | self.ipsr)
        if reg == 0xD08:
            return self.vtor if self.machine.vtor else 0
        if reg == 0xD0C:                          # AIRCR: VECTKEYSTAT, little endian
                                                  # AIRCR의 VECTKEYSTAT, 리틀 엔디언
            return 0xFA050000
        if reg == 0xD10:
            return self.scr
        if reg == 0xD14:                          # CCR: STKALIGN and UNALIGN_TRP read as one
                                                  # CCR에서 STKALIGN과 UNALIGN_TRP는 1로 읽힌다.
            return 0x208
        if reg == 0xD1C:
            return self.prio[SVCALL] << 24
        if reg == 0xD20:
            return self.prio[PENDSV] << 16 | self.prio[SYSTICK] << 24
        if reg == 0xD24:                          # SHCSR.SVCALLPENDED
                                                  # SHCSR.SVCALLPENDED 비트
            return (self.pending >> SVCALL & 1) << 15
        if self.machine.mpu:
            if reg == 0xD90:                      # MPU_TYPE: 8 regions
                                                  # MPU_TYPE의 영역 수는 8이다.
                return 0x800
            if reg == 0xD94:
                return self.mpu_ctrl
            if reg == 0xD98:
                return self.mpu_rnr
            if reg == 0xD9C:
                return self.mpu_rbar[self.mpu_rnr] | self.mpu_rnr
            if reg == 0xDA0:
                return self.mpu_rasr[self.mpu_rnr]
        return 0                                  # reserved: RAZ/WI
                                                  # 예약 영역으로 RAZ/WI다.

    def _scs_write(self, addr, size, value):
        if size != 4:
            raise EmuError(f"UNPREDICTABLE: {size}-byte write to the system control space at {addr:#010x}", self)
        reg = addr & 0xFFF
        self.attn = True
        if reg in (0x010, 0x014, 0x018):          # SysTick
                                                  # SysTick 타이머
            self._st_sync()
            if reg == 0x010:
                self.st_csr = self.st_csr & 0x10000 | value & 3 | 4
            elif reg == 0x014:
                self.st_rvr = value & 0xFFFFFF
            else:                                 # any write clears the counter and COUNTFLAG
                                                  # 어떤 값이든 쓰면 카운터와 COUNTFLAG가 지워진다.
                self.st_cvr = 0
                self.st_csr &= 7
            self._st_sync()
        elif reg == 0x100:
            self.enabled |= value << 16
        elif reg == 0x180:
            self.enabled &= ~(value << 16)
        elif reg == 0x200:
            self._pend(value << 16)
        elif reg == 0x280:
            self.pending = self.pending & ~(value << 16) | self.lines & value << 16 & ~self.active
        elif 0x400 <= reg < 0x420:
            for i in range(4):
                self.prio[reg - 0x400 + 16 + i] = value >> 8 * i & 0xC0
        elif reg == 0xD04:                        # ICSR: NMIPENDSET, PENDSVSET/CLR, PENDSTSET/CLR
                                                  # ICSR의 NMIPENDSET, PENDSVSET/CLR, PENDSTSET/CLR
            self._pend((value >> 31 & 1) << NMI | (value >> 28 & 1) << PENDSV | (value >> 26 & 1) << SYSTICK)
            self.pending &= ~((value >> 27 & 1) << PENDSV | (value >> 25 & 1) << SYSTICK)
        elif reg == 0xD08:
            if self.machine.vtor:                 # the Cortex-M0+ implements bits 31:8
                                                  # Cortex-M0+는 비트 31:8을 구현한다.
                self.vtor = value & 0xFFFFFF00
        elif reg == 0xD0C:                        # AIRCR: only SYSRESETREQ, and only with the key
                                                  # AIRCR은 키가 있을 때만 SYSRESETREQ를 처리한다.
            if value >> 16 == 0x05FA and value & 4:
                self.machine.stop('sysresetreq')
        elif reg == 0xD10:
            self.scr = value & 0x16
        elif reg == 0xD1C:
            self.prio[SVCALL] = value >> 24 & 0xC0
        elif reg == 0xD20:
            self.prio[PENDSV], self.prio[SYSTICK] = value >> 16 & 0xC0, value >> 24 & 0xC0
        elif reg == 0xD24:
            if value >> 15 & 1:
                self._pend(1 << SVCALL)
            else:
                self.pending &= ~(1 << SVCALL)
        elif self.machine.mpu and 0xD94 <= reg <= 0xDA0:
            if reg == 0xD94:
                if value & 3 == 2:
                    raise EmuError("UNPREDICTABLE: MPU_CTRL.HFNMIENA without ENABLE", self)
                self.mpu_ctrl = value & 7
            elif reg == 0xD98 or reg == 0xD9C and value & 0x10:           # RNR, or RBAR with VALID
                # RNR 또는 VALID가 설정된 RBAR
                number = value & (0xFF if reg == 0xD98 else 0xF)
                if number >= 8:
                    raise EmuError(f"UNPREDICTABLE: MPU region number {number}", self)
                self.mpu_rnr = number
            if reg == 0xD9C:
                self.mpu_rbar[self.mpu_rnr] = value & 0xFFFFFF00
            elif reg == 0xDA0:
                if value & 1 and (value >> 1 & 31 < 7 or value >> 24 & 7 == 4):
                    raise EmuError("UNPREDICTABLE: MPU region smaller than 256 bytes or with AP = 0b100", self)
                self.mpu_rasr[self.mpu_rnr] = value & 0x1707FF3F
            self._mpu_changed()

    # ---- running --------------------------------------------------------------------------------------------
    # 실행

    def tick(self):
        """One clock of this core: start the next instruction unless the core is busy, asleep or halted.
        Returns True when the core did something."""
        self.cycles = now = self.cycles + 1
        ran = bool(self._busy) or not self.attn or not self._service()
        if not ran:                               # halted or asleep
                                                  # 멈췄거나 잠든 상태
            self._skew += 1
        elif self._busy:                          # cycle-weighted: inside an instruction or an exception entry
                                                  # 사이클 가중 방식으로 명령 실행 또는 예외 진입 도중이다.
            self._busy -= 1
            self._skew += 1
        else:
            pc = self._regs[15]
            try:
                op = self._code.get(pc) or self._fetch(pc)
                self._hist.append(pc)
                if self._trace:
                    self._hook(self._trace, self.index, pc & M, op.text)
                extra = op()
                if self._weighted:
                    self._busy += op.cyc - 1 + (extra or 0)
            except Fault as fault:
                self._fault(fault.args[0])
            except Stop:
                self.cycles -= 1
                raise
        if now >= self._st_fire:
            self._st_sync()
        return ran

    def call(self, func, *args, sp=None, max_steps=50_000_000):
        """Call the function at 'func' on this core alone, AAPCS style, and return r0.

        Up to four word arguments go to r0-r3 and the rest on the stack; a 64-bit argument is passed as
        two words (low, high) and a 64-bit result is in r0 and r1.  The call uses the current stack
        (or 'sp') and the current mode; interrupts of this core stay live, the other cores stand still.
        Afterwards SP, LR and PC are as before, so run() can go on with the program that was interrupted
        if that can stand the loss of r0-r3, r12 and the flags (an idle loop can; WFI just returns).
        A call that does not return raises EmuError; the core is then as if it had not been called, except for
        what the function has done to memory, devices and system registers.
        """
        R = self._regs
        if sp is None and R[13] in (0, 0xFFFFFFFC):
            raise EmuError("call: the core has no stack yet; call reset() first, or pass sp")
        words = [to_word(arg) for arg in args]
        before, flags, context = R[:], self.flags[:], {name: getattr(self, name) for name in self._context}
        R[13] = (R[13] if sp is None else sp) - 4 * len(words[4:]) & 0xFFFFFFF8
        R[:len(words[:4])] = words[:4]
        R[14], R[15], self.thumb, self.sleeping, self.attn = CALL_RETURN | 1, func & 0xFFFFFFFE, 1, False, True
        try:
            for i, word in enumerate(words[4:]):
                self._raw[5](R[13] + 4 * i, word)
            end = self.machine._advance([self], max_steps, frozenset({CALL_RETURN}))
            if end != 'until':
                why = {'max_steps': f"{max_steps} steps are used up",
                       'idle': "the core is halted, or asleep with nothing to wake it"}
                raise EmuError(f"call of {func:#010x} did not return: "
                               f"{why.get(end, f'the machine was stopped ({end})')}", self)
        except BaseException as error:
            R[:], self.flags[:] = before, flags
            vars(self).update(context)
            self.pending &= ~self._faults_mask    # one that the function has left behind
                                                  # 함수가 남긴 것
            self._set_mode()
            self.attn = True
            if isinstance(error, Fault):
                raise EmuError(f"call: {error} (stack arguments)", self) from None
            raise
        if context['_psp_active']:                # the function may have changed CONTROL.SPSEL
                                                  # 함수가 CONTROL.SPSEL을 바꿨을 수 있다.
            self.psp = before[13]
        else:
            self.msp = before[13]
        R[14:] = before[14:]
        return R[0]

    # ---- diagnostics ----------------------------------------------------------------------------------------
    # 진단

    def report(self, reason):
        """Multi-line description of the core for EmuError."""
        R, where = self._view, self.machine.symbolize
        lines = [f"cmsim: core {self.index}: {reason}"]
        for row in range(0, 16, 4):
            lines.append("  " + "  ".join(f"{REG[i]:<3} = {R[i]:08x}" for i in range(row, row + 4)))
        flags = ''.join(c if on else c.lower() for c, on in zip("NZCV", self.flags))
        lines.append(f"  xpsr = {self.xpsr:08x} [{flags}] {exc_name(self.ipsr)}   primask = {self._primask}   "
                     f"control = {self._control}   msp = {self.msp:08x}   psp = {self.psp:08x}")
        lines.append(f"  steps = {self.steps}   cycles = {self.cycles}   pending = {self.pending:#x}   "
                     f"active = {self._active_names()}   sleeping = {self.sleeping}")
        lines += self._status()
        for step, fault, pc, mode in self._faults:            # oldest first
                                                              # 오래된 것부터
            lines.append(f"  fault in step {step} ({mode}): {fault}; pc = {pc:08x} {where(pc) or ''}".rstrip())
        for name, value in (("pc", R[15]), ("lr", R[14] & ~1)):
            if where(value):
                lines.append(f"  {name} is in {where(value)}")
        for cpu in self.machine.cores:
            if cpu is not self:
                state = "halted" if cpu.halted else f"asleep ({cpu.sleeping})" if cpu.sleeping else "running"
                lines.append(f"  core {cpu.index}: pc = {cpu.pc:08x} ({where(cpu.pc)}), {exc_name(cpu.ipsr)}, {state}")
        lines.append("  last executed instructions, oldest first:")
        for pc in self._hist:
            op = next((mode[2][pc] for mode in self._modes.values() if pc in mode[2]), None)
            lines.append(self._history_line(pc, op.text if op else '?'))
        return "\n".join(lines)

    def _history_line(self, pc, text):
        return f"    {pc:08x}  {text:<28} {self.machine.symbolize(pc) or ''}".rstrip()

    def _status(self):
        """More lines for report(), for a core with more to tell."""
        return []

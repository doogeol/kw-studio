"""One Cortex-M3: what ARMv7-M has beyond ARMv6-M.

Cpu7 is a Cpu (cpu.py: registers, stepping, sleep, SysTick, call(), report()) with the instructions of thumb2.py and with
the exception model, the system registers, the memory accesses and the MPU of ARMv7-M.  The machine drives both kinds of
core in the same way.

Exceptions  Priorities have 8 bits, of which the upper prio_bits exist; AIRCR.PRIGROUP splits them into group and
            subpriority.  MemManage, BusFault and UsageFault set their bits in CFSR and are taken if they are enabled in SHCSR
            and urgent enough, else they become a HardFault with HFSR.FORCED.  A fault at the priority of HardFault, NMI or
            FAULTMASK is a lockup: EmuError.  All bus faults are precise.
Time        In the cycle-weighted schedule an exception entry takes 12 cycles, a return 12 after the instruction that starts
            it, and a tail-chained entry 6 (Cortex-M3 TRM, 3.9.1).  Entry is one action in its first cycle.  An
            exception that comes before the first instruction of a handler and is more urgent uses the frame that is there
            already (late arrival, B1.5.11); it adds 6 cycles.
R[15]       holds the address of the next instruction and above it the ITSTATE, see thumb2.py.  Everything that leaves the
            core is masked: the registers seen from outside, the trace hook, the stacked return address.

Section numbers in comments refer to the ARMv7-M Architecture Reference Manual, DDI 0403E; "TRM" is the Cortex-M3 Technical
Reference Manual, DDI 0337H.
"""
from .bus import PAGE
from .cpu import FAULT_LEVEL, HARDFAULT, NMI, PENDSV, SVCALL, SYSTICK, Cpu, Registers, Stop, default_rights, exc_name
from .errors import Cause, EmuError, Fault
from .thumb2 import DIVBYZERO, INVPC, INVSTATE, REFILL, UNALIGNED, Decoder

M = 0xFFFFFFFF
MEMMANAGE, BUSFAULT, USAGEFAULT, DEBUGMON = 4, 5, 6, 12
# CFSR (B3.2.15): MemManage in bits 7:0, BusFault in 15:8, UsageFault in 31:16 (see thumb2.py).
# CFSR(B3.2.15)의 비트 7:0은 MemManage, 15:8은 BusFault, 31:16은 UsageFault다(thumb2.py 참조).
IACCVIOL, DACCVIOL, MUNSTKERR, MSTKERR, MMARVALID = 1 << 0, 1 << 1, 1 << 3, 1 << 4, 1 << 7
IBUSERR, PRECISERR, UNSTKERR, STKERR, BFARVALID = 1 << 8, 1 << 9, 1 << 11, 1 << 12, 1 << 15
VECTTBL, FORCED, DEBUGEVT = 1 << 1, 1 << 30, 1 << 31                              # HFSR (B3.2.16)
    # HFSR 레지스터(B3.2.16)
NONBASETHRDENA, USERSETMPEND, UNALIGN_TRP, DIV_0_TRP, BFHFNMIGN, STKALIGN = 1, 2, 8, 0x10, 0x100, 0x200           # CCR
    # CCR 레지스터
TRCENA, MON_EN, MON_PEND = 1 << 24, 1 << 16, 1 << 17                              # DEMCR
    # DEMCR 레지스터
# SHCSR (B3.2.13): bit -> exception number.
# SHCSR(B3.2.13)의 비트별 예외 번호
SHCSR_ACTIVE = {0: MEMMANAGE, 1: BUSFAULT, 3: USAGEFAULT, 7: SVCALL, 8: DEBUGMON, 10: PENDSV, 11: SYSTICK}
SHCSR_PENDED = {12: USAGEFAULT, 13: MEMMANAGE, 14: BUSFAULT, 15: SVCALL}
SHCSR_ENABLE = {16: MEMMANAGE, 17: BUSFAULT, 18: USAGEFAULT}
# Registers that never change (TRM, table 4-1): CPUID of an r2p0 and what the core implements.
# 바뀌지 않는 레지스터다(TRM 표 4-1). r2p0의 CPUID와 코어의 구현 항목이다.
CONSTANT = {0xD00: 0x412FC230, 0xD40: 0x30, 0xD44: 0x200, 0xD48: 0x100000, 0xD50: 0x30, 0xD60: 0x01141110, 0xD64: 0x02112000,
            0xD68: 0x21232231, 0xD6C: 0x01111131, 0xD70: 0x01310102}
ENTRY, RETURN, CHAIN = 12, 12, 6                  # cycles, see above
                                                  # 사이클 수는 위 설명 참조
MPU_REGIONS = 8


class Registers7(Registers):
    """cpu.regs of an ARMv7-M core: the PC without the ITSTATE that the core keeps above it.  Setting the PC to another
    address leaves an IT block; setting another register does not."""

    def __getitem__(self, index):
        value = self._cpu._regs[index]
        if isinstance(index, slice):
            return [x & M for x in value]
        return value & M

    def __setitem__(self, index, value):
        regs = self._cpu._regs
        place = regs[15]
        regs[15] = place & M
        try:
            super().__setitem__(index, value)
        finally:
            if regs[15] == place & M:
                regs[15] = place

    def __eq__(self, other):
        return self[:] == other

    def __repr__(self):
        return repr(self[:])


class Cpu7(Cpu):
    _context = Cpu._context + ('_basepri', '_faultmask')
    _faults_mask = 1 << HARDFAULT | 1 << MEMMANAGE | 1 << BUSFAULT | 1 << USAGEFAULT

    def __init__(self, machine, index):
        self._prio_mask = 0xFF00 >> machine.prio_bits & 0xFF
        self._irqs = (1 << machine.irqs) - 1 << 16                # the external interrupts that exist, by exception number
            # 예외 번호별로 존재하는 외부 인터럽트
        self._it_places = {}                                      # address -> places inside IT blocks with a decoded instruction
            # 주소별로 IT 블록 안에 디코딩된 명령이 있는 위치
        self._default_perms = {}                                  # address >> 5 -> rights where no MPU applies
            # 주소 >> 5에 해당하는 MPU 미적용 시 권한
        self._slow = machine.bus.slow_accessors(index, self._scs_read, self._scs_write)
        super().__init__(machine, index)
        self._view = Registers7(self)
        self.entry_cycles = ENTRY

    def _clear(self, vector_table):
        self._basepri = self._faultmask = self.prigroup = 0
        self.cfsr = self.hfsr = self.dfsr = self.fault_addr = 0   # MMFAR and BFAR are one register (TRM, table 4-1)
            # MMFAR와 BFAR는 하나의 레지스터다(TRM 표 4-1).
        self.ccr, self.actlr, self.demcr, self._cyc_on = STKALIGN, 0, 0, 0
        self._cyc_count, self._cyc_from = 0, None                 # CYCCNT, and the clock at which it was right; None: it stands
            # CYCCNT와 이 값이 맞았던 클록이다. None이면 멈춰 있다.
        self._exclusive = False                                   # the local monitor: it holds no address
            # 로컬 모니터는 주소를 저장하지 않는다.
        self._moving_frame = False                                # stacking or unstacking: BFHFNMIGN does not apply
            # 스택 저장이나 복원에는 BFHFNMIGN을 적용하지 않는다.
        super()._clear(vector_table)
        self.flags[:] = [0] * 5                                   # Q is the fifth one
            # Q는 다섯 번째다.
        self.prio[4:] = [0] * 252

    # ---- registers ----------------------------------------------------------------------------------------------
    # 레지스터

    pc = property(lambda self: self._regs[15] & M, lambda self, value: self._view.__setitem__(15, value))

    @property
    def xpsr(self):
        n, z, c, v, q = self.flags
        state = self._regs[15] >> 32
        return (n << 31 | z << 30 | c << 29 | v << 28 | q << 27 | (state & 3) << 25 | self.thumb << 24 |
                (state & 0xFC) << 8 | self.ipsr)

    @xpsr.setter
    def xpsr(self, value):                        # sets the flags, the T bit and the IT state; IPSR is left alone
                                                  # 플래그, T 비트와 IT 상태를 설정하고 IPSR은 그대로 둔다.
        self._set_flags(value)
        self.thumb = value >> 24 & 1
        self._regs[15] = self._regs[15] & M | self._it_state(value) << 32
        self.attn = True

    def _set_flags(self, value):
        self.flags[:] = value >> 31 & 1, value >> 30 & 1, value >> 29 & 1, value >> 28 & 1, value >> 27 & 1

    def _it_state(self, psr):
        state = psr >> 25 & 3 | psr >> 8 & 0xFC
        if state and not state & 15:
            raise EmuError(f"xPSR {psr:#010x} holds the state of an interrupted LDM or STM, which this simulator cannot "
                           "continue; with another instruction it is UNPREDICTABLE", self)
        return state

    @property
    def basepri(self):
        return self._basepri

    @basepri.setter
    def basepri(self, value):
        self._basepri = value & self._prio_mask
        self.attn = True

    @property
    def faultmask(self):
        return self._faultmask

    @faultmask.setter
    def faultmask(self, value):
        self._faultmask = value & 1
        self._set_mode()                          # the MPU may not apply at this priority
                                                  # 이 우선순위에서는 MPU가 적용되지 않을 수 있다.
        self.attn = True

    def _irq_mask(self, irq):
        if not (0 <= irq < self.machine.irqs or irq + 16 in (NMI, MEMMANAGE, BUSFAULT, USAGEFAULT, SVCALL, DEBUGMON, PENDSV,
                                                             SYSTICK)):
            raise EmuError(f"there is no interrupt {irq}")
        return 1 << irq + 16

    def _status(self):
        return [f"  basepri = {self._basepri:#04x}   faultmask = {self._faultmask}   it = {self._regs[15] >> 32:#04x}   "
                f"cfsr = {self.cfsr:#010x}   hfsr = {self.hfsr:#010x}   mmfar/bfar = {self.fault_addr:#010x}"]

    def _history_line(self, pc, text):
        return f"    -------- entry: {exc_name(-pc)}" if pc < 0 else super()._history_line(pc & M, text)

    # ---- memory access ------------------------------------------------------------------------------------------
    # 메모리 접근

    def _set_mode(self):
        """As Cpu._set_mode(), with the accesses of ARMv7-M.  Bit 0 of the key: the MPU applies; bit 1: unprivileged code."""
        mpu = self.mpu_ctrl & 1 and (self.mpu_ctrl & 2 or not (self.active & FAULT_LEVEL or self._faultmask))
        key = (0 if self.ipsr or not self._control & 1 else 2) | (1 if mpu else 0)
        mode = self._modes.get(key)
        if mode is None:
            shift, code = 3 if key & 2 else 0, {}
            access, user = self._accessors(shift if key else None, mpu), self._accessors(3, mpu)
            decoded = {} if key else code
            self._caches += [code, decoded] if key else [code]
            rights = self._permissions if mpu else default_rights
            mode = self._modes[key] = (access, code, decoded, Decoder(self, access, user, self._fetch_halfword, not key),
                                       rights, 4 << shift)
        self._access, self._code, self._decoded, self._decode, self._rights, self._xbit = mode

    def _permissions(self, addr):
        if addr >> 20 == 0xE00:                   # decided by the registers themselves: a violation is a BusFault (B3.1.1)
                                                  # 레지스터 자체에서 결정한다. 위반하면 BusFault다(B3.1.1).
            rights = self._perms[addr >> 5] = 0o33
            return rights
        return super()._permissions(addr)

    def _default_permissions(self, addr):
        rights = self._default_perms[addr >> 5] = 0o33 if addr >> 20 == 0xE00 else default_rights(addr)
        return rights

    def _accessors(self, shift, mpu):
        """(read8, read16, read32, write8, write16, write32).  shift: None: privileged without an MPU, nothing to check;
        0 / 3: check the rights of privileged / unprivileged code; mpu: of the MPU, not of the default memory map.

        Unlike the bus these know the address of a fault, allow unaligned halfwords and words, and tell the global monitor
        about every write that it wants to see."""
        bus, core, user = self.machine.bus, self.index, shift == 3
        bus_read, bus_write = self._slow
        rpages, wpages = bus.rpages, bus.wpages
        perms, lookup = (self._perms, self._permissions) if mpu else (self._default_perms, self._default_permissions)

        def slow_read(addr, size):
            if addr >> 20 == 0xE00:
                return self._ppb_read(addr, size, user)
            try:
                return bus_read(addr, size)
            except Fault as fault:
                return self._bus_fault(fault.args[0], addr)

        def slow_write(addr, size, value):
            if addr >> 20 == 0xE00:
                self._ppb_write(addr, size, value, user)
                return
            try:
                bus_write(addr, size, value)
            except Fault as fault:
                self._bus_fault(fault.args[0], addr)
            if bus.monitor:
                bus.monitor.written(addr, size, core)

        def allow(addr, need, what):
            rights = perms.get(addr >> 5)
            if not (lookup(addr) if rights is None else rights) & need << shift:
                raise Fault(Cause(f"{what} at {addr:#010x} is not permitted", MEMMANAGE, DACCVIOL, addr))

        def reader(size, step, small):
            """step: log2 of the size, and the number of the view of a page; small: the readers for smaller sizes."""
            low = size - 1

            def split(addr):
                part = self._unaligned(addr, size)
                return sum(small[part](addr + i & M) << 8 * i for i in range(0, size, part))

            def read(addr):
                if addr & low:
                    return split(addr)
                try:
                    return rpages[addr >> PAGE][step][(addr & 255) >> step]
                except KeyError:
                    return slow_read(addr, size)

            def checked(addr):
                if addr & low:
                    return split(addr)
                allow(addr, 1, "read")
                return read(addr)
            return read if shift is None else checked

        def writer(size, step, small):
            low, mask = size - 1, (1 << 8 * size) - 1

            def split(addr, value):
                part = self._unaligned(addr, size)
                for i in range(0, size, part):
                    small[part](addr + i & M, value >> 8 * i)

            def write(addr, value):
                if addr & low:
                    return split(addr, value)
                try:
                    wpages[addr >> PAGE][step][(addr & 255) >> step] = value & mask
                except KeyError:
                    slow_write(addr, size, value & mask)

            def checked(addr, value):
                if addr & low:
                    return split(addr, value)
                allow(addr, 2, "write")
                write(addr, value)
            return write if shift is None else checked

        functions = []
        for make in (reader, writer):
            small = {}
            for step, size in enumerate((1, 2, 4)):
                small[size] = make(size, step, small)
            functions += small.values()
        return tuple(functions)

    def _unaligned(self, addr, size):
        """An unaligned halfword or word access (A3.2.1): the size of the parts that it is done in."""
        if self.ccr & UNALIGN_TRP:
            self._usage_fault(f"unaligned access at {addr:#010x} with CCR.UNALIGN_TRP set", UNALIGNED)
        for end in (addr, addr + size - 1 & M):
            region = self.machine.bus.find(end)
            if end >> 29 in (2, 5, 6, 7) or region is not None and region.data is None:
                raise EmuError(f"UNPREDICTABLE: unaligned access to device memory at {addr:#010x}", self)
        if (addr ^ addr + size - 1 & M) >> 29:
            raise EmuError(f"UNPREDICTABLE: unaligned access at {addr:#010x} across a 0.5 GB boundary", self)
        part = 2 if size == 4 and not addr & 1 else 1
        if self._weighted:                        # TRM, 3.3.2: one more bus access is one more cycle, two for an odd word
                                                  # TRM 3.3.2에 따라 버스에 한 번 더 접근하면 1사이클, 홀수 주소의 워드이면
                                                  # 2사이클이 추가된다.
            self._busy += 2 if size == 4 and part == 1 else 1
        return part

    def _bus_fault(self, text, addr):
        """A data access failed on the bus.  Handlers with a negative priority may ask to ignore that (CCR.BFHFNMIGN): then
        the status is set, and a load gets 0."""
        cause = Cause(text, BUSFAULT, PRECISERR, addr)
        if self.ccr & BFHFNMIGN and not self._moving_frame and self._exec_priority() < 0:
            self._record(cause)
            return 0
        raise Fault(cause)

    def _usage_fault(self, text, status):
        raise Fault(Cause(text, USAGEFAULT, status))

    def _unpredictable(self, why):
        raise EmuError(f"UNPREDICTABLE: {why}", self)

    def _divide_by_zero(self):
        if self.ccr & DIV_0_TRP:
            self._usage_fault("division by zero with CCR.DIV_0_TRP set", DIVBYZERO)
        return 0

    # Exclusive accesses (A3.4).  The local monitor of the Cortex-M3 treats the whole memory as one block: any store
    # exclusive fits any load exclusive before it.  Ordinary stores of the core leave it alone.
    # 배타적 접근(A3.4)이다. Cortex-M3의 로컬 모니터는 메모리 전체를 한 블록으로 보므로 어떤 배타적 저장이든 앞선 어떤 배타적
    # 로드와도 짝이 맞는다. 코어의 일반 저장은 모니터를 건드리지 않는다.

    def _exclusive_target(self, addr, size):
        if addr & size - 1:
            self._usage_fault(f"unaligned exclusive access at {addr:#010x}", UNALIGNED)
        region = self.machine.bus.find(addr)
        if addr >> 20 == 0xE00 or region is not None and region.data is None:
            self._unpredictable(f"exclusive access to device memory at {addr:#010x}")

    def _load_exclusive(self, addr, size, read):
        self._exclusive_target(addr, size)
        value = read(addr)
        self._exclusive = True
        if self.machine.bus.monitor:
            self.machine.bus.monitor.load(addr, self.index)
        return value

    def _store_exclusive(self, addr, size, write, value):
        """0: written, 1: not written."""
        self._exclusive_target(addr, size)
        monitor = self.machine.bus.monitor
        passed = self._exclusive and (monitor is None or monitor.passes(addr, self.index))
        if passed:
            write(addr, value)
        self._exclusive = False
        return 0 if passed else 1

    # ---- instruction fetch --------------------------------------------------------------------------------------
    # 명령 인출

    def _fetch(self, place):
        """As Cpu._fetch(), for a place: an address with the ITSTATE above it."""
        pc = place & M
        if pc in self._stops:
            raise Stop
        self._arrived(pc)
        op = self._decoded.get(place)
        if op is None:
            op = self._decode(place)              # checks the rights of what it fetches
                                                  # 가져오는 대상의 권한을 검사한다.
            self.machine.bus.mark_code(pc)
            self.machine.bus.mark_code(pc + op.size - 2)
            if place != pc:
                self._it_places.setdefault(pc, set()).add(place)
        else:
            for addr in range(pc, pc + op.size, 2):
                self._check_execute(addr)
        self._decoded[place] = self._code[place] = op
        return op

    def _fetch_halfword(self, addr):
        self._check_execute(addr)
        try:
            return self.machine.bus.fetch(addr)
        except Fault as fault:
            raise Fault(Cause(fault.args[0], BUSFAULT, IBUSERR)) from None

    def _check_execute(self, addr):
        if not self._rights(addr) & self._xbit:   # XN of the default memory map counts without an MPU, too (B1.5.14)
                                                  # MPU가 없어도 기본 메모리 맵의 XN이 적용된다(B1.5.14).
            raise Fault(Cause(f"instruction fetch at {addr:#010x} is not permitted", MEMMANAGE, IACCVIOL))

    def _forget(self, lo, hi):
        hit = super()._forget(lo, hi)
        if self._it_places:
            for pc in [pc for pc in self._it_places if (lo & ~1) - 2 <= pc < hi]:
                for place in self._it_places[pc]:
                    for cache in self._caches:
                        if place in cache and pc + cache[place].size > lo:
                            del cache[place]
                            hit = True
        return hit

    # ---- exceptions: priorities ---------------------------------------------------------------------------------
    # 예외 우선순위

    def _group(self, priority):
        """The group priority (B1.5.4): what decides about preemption.  Negative priorities are fixed."""
        return priority if priority < 0 else priority >> self.prigroup + 1 << self.prigroup + 1

    def _base_priority(self):
        """The execution priority without PRIMASK, which does not matter for WFI."""
        active, best = self.active, 256
        while active:
            low = active & -active
            best = min(best, self.prio[low.bit_length() - 1])
            active ^= low
        best = 256 if best == 256 else self._group(best)
        if self._basepri:
            best = min(best, self._group(self._basepri))
        return min(best, -1) if self._faultmask else best

    def _escalate(self, number, why, status=FORCED):
        """The exception that a synchronous one with this number leads to: itself, or a HardFault, or a lockup (B1.5.4)."""
        level = self._exec_priority()
        if self.enabled >> number & 1 and self.prio[number] < level:
            return number
        if level < 0:
            raise EmuError(f"lockup: {why} at priority {level} (active exceptions: {self._active_names()}, "
                           f"FAULTMASK = {self._faultmask})", self)
        self.hfsr |= status
        return HARDFAULT

    def _record(self, cause):
        """Fault status and address.  There is one address register: the two VALID bits exclude each other."""
        self.cfsr |= cause.status
        if cause.addr is not None:
            self.fault_addr = cause.addr
            valid = MMARVALID if cause.number == MEMMANAGE else BFARVALID
            self.cfsr = self.cfsr & ~(MMARVALID | BFARVALID) | valid

    # ---- exceptions: entry --------------------------------------------------------------------------------------
    # 예외 진입

    def _fault(self, reason):
        """Synchronous fault of the current instruction.  A plain text comes from _service(): the T bit is clear."""
        cause = reason if isinstance(reason, Cause) else Cause(reason, USAGEFAULT, INVSTATE)
        self._record(cause)
        self._note_fault(str(cause))
        if cause.number == DEBUGMON:              # a BKPT
                                                  # BKPT 명령
            self.dfsr |= 2
        self._stack(self._escalate(cause.number, cause, DEBUGEVT if cause.number == DEBUGMON else FORCED), cause.ici << 12)

    def _enter(self, number):
        """Take a pending exception, between two instructions."""
        if self.ipsr and self._hist and self._hist[-1] == -self.ipsr:     # the handler has not executed anything yet
            # 핸들러는 아직 아무것도 실행하지 않았다.
            self.active &= ~(1 << self.ipsr)      # late arrival: it waits again, and its frame serves the new one
                                                  # 늦게 도착한 예외 때문에 다시 대기하고 프레임은 새 예외에 쓴다.
            self.pending |= 1 << self.ipsr
            self._vector_to(number, self._regs[14], CHAIN)
        else:
            self._stack(number)

    def _stack(self, number, ici=0):
        """Exception entry: push the frame on the current stack and start the handler (B1.5.6).  ici: more bits of the
        stacked xPSR."""
        R = self._regs
        sp, aligned = R[13], self.ccr >> 9 & 1
        frame = sp - 0x20 & (0xFFFFFFF8 if aligned else 0xFFFFFFFC)
        lr = 0xFFFFFFF1 if self.ipsr else 0xFFFFFFFD if self._psp_active else 0xFFFFFFF9
        write32, self._moving_frame = self._access[5], True               # stacking has the rights of the interrupted code
            # 스택에 저장할 때 중단된 코드의 권한을 쓴다.
        try:
            for i, word in enumerate((R[0], R[1], R[2], R[3], R[12], R[14], R[15] & M,
                                      self.xpsr | ici | (sp >> 2 & aligned) << 9)):
                write32(frame + 4 * i & M, word)
        except Fault as fault:
            number = self._derived(fault.args[0], number)
        finally:
            self._moving_frame = False
        R[13] = frame
        self._vector_to(number, lr, ENTRY)

    def _derived(self, cause, original):
        """Stacking for an exception failed (B1.5.11): the more urgent one of the two is taken, the other one waits."""
        self.cfsr |= MSTKERR if cause.number == MEMMANAGE else STKERR     # the address registers stay as they are
            # 주소 레지스터는 그대로 둔다.
        why = f"{cause} (stacking for {exc_name(original)})"
        self._note_fault(why)
        derived = self._escalate(cause.number, why)
        if self._group(self.prio[derived]) < self._group(self.prio[original]):
            self.pending |= 1 << original
            return derived
        self.pending |= 1 << derived
        return original

    def _vector_to(self, number, lr, cycles=CHAIN):
        """Start the handler of an exception; lr is the EXC_RETURN value it gets."""
        try:
            vector = self._raw[2](self.vtor + 4 * number & M)             # always with the default memory map (B3.5.1)
                # 항상 기본 메모리 맵을 쓴다(B3.5.1).
        except Fault as fault:
            why = f"{fault} (vector of {exc_name(number)})"
            self.hfsr |= VECTTBL
            if number <= HARDFAULT:
                raise EmuError(f"lockup: {why}", self) from None
            self._note_fault(why)
            self.pending |= 1 << number
            self._vector_to(HARDFAULT, lr, cycles)
            return
        R = self._regs
        self._control &= 1
        self._select_sp(False)
        self.ipsr = number
        self.active |= 1 << number
        self.pending &= ~(1 << number)
        R[14], R[15], self.thumb = lr, vector & 0xFFFFFFFE, vector & 1
        self.event, self._exclusive = True, False
        self._hist.append(-number)
        if self._weighted:
            self._busy += cycles
        self._set_mode()
        self.attn = True

    # ---- exceptions: return -------------------------------------------------------------------------------------
    # 예외 복귀

    def _exc_return(self, value):
        """BX, POP, LDM or LDR loaded an EXC_RETURN value into the PC in handler mode (B1.5.8)."""
        R, number, kind = self._regs, self.ipsr, value & 0xF
        if value >> 4 != 0xFFFFFFF:
            raise EmuError(f"UNPREDICTABLE exception return from {exc_name(number)} with EXC_RETURN {value:#010x}", self)
        if self._weighted:                        # the instruction has counted a pipeline refill already
                                                  # 명령에서 파이프라인을 다시 채우는 비용을 이미 셌다.
            self._busy -= REFILL
        wrong = None
        if not self.active >> number & 1:
            wrong = f"{exc_name(number)} is not active"
        elif kind not in (1, 9, 13):
            wrong = f"{value:#010x} is not an EXC_RETURN value"
        elif kind != 1 and self.active.bit_count() > 1 and not self.ccr & NONBASETHRDENA:
            wrong = f"to thread mode, but other exceptions are active ({self._active_names()})"
        self.active &= ~(1 << number)
        self.pending |= self.lines & 1 << number
        if number != NMI:
            self._faultmask = 0
        if wrong:
            self._return_fault(value, wrong)
            return
        following = self._ready()
        if following:                             # tail-chaining (B1.5.12): the frame is not popped, valid or not
                                                  # 꼬리 연결(B1.5.12)에서는 유효 여부와 관계없이 프레임을 꺼내지 않는다.
            self._vector_to(following, value)
            return
        self._control = self._control & 1 | (2 if kind == 13 else 0)
        self._select_sp(kind == 13)
        self.ipsr = number if kind == 1 else 0
        self._set_mode()                          # unstacking has the rights of the code returned to
                                                  # 스택에서 복원할 때 복귀할 코드의 권한을 쓴다.
        frame, read32, self._moving_frame = R[13], self._access[2], True
        try:
            words = [read32(frame + 4 * i & M) for i in range(8)]
        except Fault as fault:
            cause = fault.args[0]
            self.cfsr |= MUNSTKERR if cause.number == MEMMANAGE else UNSTKERR
            why = f"{cause} (unstacking on exception return)"
            self._note_fault(why)
            self._vector_to(self._escalate(cause.number, why), value)     # the frame stays where it is
                # 프레임은 제자리에 둔다.
            return
        finally:
            self._moving_frame = False
        psr = words[7]
        if (kind == 1) != (psr & 0x1FF != 0):     # the frame stays, as after its restoration in the manual
                                                  # 매뉴얼에서 복원한 뒤처럼 프레임은 그대로 둔다.
            self._return_fault(value, f"exception number {psr & 0x1FF} in the stacked xPSR")
            return
        state = self._it_state(psr)
        R[0], R[1], R[2], R[3], R[12], R[14], pc = words[:7]
        R[13] = (frame + 0x20 | (psr >> 9 & self.ccr >> 9 & 1) << 2) & M  # xPSR bit 9: undo the alignment padding
            # xPSR 비트 9를 보고 정렬 패딩을 되돌린다.
        R[15] = pc & 0xFFFFFFFE | state << 32     # bit 0 of the stacked PC is ignored
                                                  # 스택에 저장한 PC의 비트 0은 무시한다.
        self._set_flags(psr)
        self.thumb, self.ipsr = psr >> 24 & 1, psr & 0x1FF
        self.event, self._exclusive, self.attn = True, False, True
        if self._weighted:
            self._busy += RETURN
        if kind != 1 and not self.active and self.scr & 2 and not self._ready(wfi=True):       # SCR.SLEEPONEXIT
            # SCR.SLEEPONEXIT 비트
            self.sleeping = 'wfi'

    def _return_fault(self, value, why):
        """An exception return that fails its checks: a UsageFault that is entered without stacking."""
        why = f"exception return refused: {why}"
        self.cfsr |= INVPC
        self._note_fault(why)
        self._vector_to(self._escalate(USAGEFAULT, why), value)

    # ---- instructions that need the core ------------------------------------------------------------------------
    # 코어가 필요한 명령

    def _svc(self):                               # the PC is behind the SVC already: that is its return address
                                                  # PC는 이미 SVC 다음을 가리킨다. 이 주소가 복귀 주소다.
        if self.prio[SVCALL] < self._exec_priority():
            self._pend(1 << SVCALL)
            return
        why = "SVC at a priority that does not allow SVCall"
        self._note_fault(why)
        self._stack(self._escalate(SVCALL, why))

    def _bkpt(self, imm):
        hook = self.machine.on_bkpt
        if not (hook and self._hook(hook, self, imm)):
            raise Fault(Cause(f"BKPT #{imm} without a debugger", DEBUGMON))

    def _cps(self, disable, masks=2):
        if self._privileged():
            if masks & 2:
                self.primask = disable
            if masks & 1 and (not disable or self._exec_priority() > -1):
                self.faultmask = disable

    def _mrs(self, sysm):
        if sysm < 8:                              # xPSR combinations; EPSR reads as zero
                                                  # xPSR 조합이다. EPSR은 0으로 읽힌다.
            return (self.ipsr if sysm & 1 else 0) | (0 if sysm & 4 else self.xpsr & 0xF8000000)
        if sysm in (17, 18):
            return self._basepri if self._privileged() else 0
        if sysm == 19:
            return self._faultmask if self._privileged() else 0
        return super()._mrs(sysm)

    def _msr(self, sysm, value):
        if sysm < 8:
            if not sysm & 4:
                self._set_flags(value)
        elif sysm in (17, 18):
            value &= self._prio_mask
            if self._privileged() and (sysm == 17 or value and (value < self._basepri or not self._basepri)):
                self.basepri = value
        elif sysm == 19:
            self._cps(value & 1, 1)
        else:
            super()._msr(sysm, value)

    # ---- private peripheral bus: system control space and cycle counter -----------------------------------------
    # 전용 주변 장치 버스의 시스템 제어 공간과 사이클 카운터

    def _ppb_check(self, addr, size, user, what):
        """Returns the offset in the system control space, or -1 for the DWT; refuses what cannot be accessed."""
        if user and not (addr == 0xE000EF00 and self.ccr & USERSETMPEND):
            raise Fault(Cause(f"unprivileged {what} the private peripheral bus at {addr:#010x}", BUSFAULT, PRECISERR, addr))
        offset = addr - 0xE000E000
        if 0 <= offset < 0x1000:
            if size != 4 and not (0x400 <= offset < 0x4F0 or 0xD18 <= offset < 0xD24 or 0xD28 <= offset < 0xD2C):
                self._unpredictable(f"{size}-byte {what} the system control space at {addr:#010x}")
            return offset
        if addr >> 12 != 0xE0001:
            return self._bus_fault(f"{what} {addr:#010x}: this unit of the private peripheral bus is not modelled", addr) - 1
        if size != 4:
            self._unpredictable(f"{size}-byte {what} the DWT at {addr:#010x}")
        return -1

    def _ppb_read(self, addr, size, user=False):
        reg = self._ppb_check(addr, size, user, "read of")
        if reg >= 0:
            return self._scs_word(reg & ~3) >> 8 * (reg & 3) & (1 << 8 * size) - 1
        if not self.demcr & TRCENA:               # the DWT answers only when it is enabled in DEMCR
                                                  # DWT는 DEMCR에서 켠 경우에만 응답한다.
            return 0
        if not self.machine.cycle_counter:        # NOCYCCNT
                                                  # NOCYCCNT 비트
            return 0x42000000 if addr == 0xE0001000 else 0
        return {0xE0001000: 4 << 28 | self._cyc_on, 0xE0001004: self.cyccnt}.get(addr, 0)

    def _ppb_write(self, addr, size, value, user=False):
        reg = self._ppb_check(addr, size, user, "write to")
        if reg >= 0:
            self._scs_store(reg, size, value)
        elif not self.machine.cycle_counter:
            if self.demcr & TRCENA and addr == 0xE0001000 and value & 1:
                self._unpredictable("DWT_CTRL.CYCCNTENA of a core without a cycle counter")
        elif self.demcr & TRCENA and addr == 0xE0001000:
            self._cyc_on = value & 1
            self._cyc_switch()
        elif self.demcr & TRCENA and addr == 0xE0001004:
            self._cyc_count = value
            self._cyc_from = None if self._cyc_from is None else self.cycles

    @property
    def cyccnt(self):
        """DWT_CYCCNT.  It counts the clock of the core, also while the core sleeps."""
        return self._cyc_count if self._cyc_from is None else self._cyc_count + self.cycles - self._cyc_from & M

    def _cyc_switch(self):
        self._cyc_count = self.cyccnt
        self._cyc_from = self.cycles if self._cyc_on and self.demcr & TRCENA else None

    def _scs_read(self, addr, size):              # for the bus; the core itself does not come this way
                                                  # 버스용이다. 코어 자체는 이 경로로 오지 않는다.
        return self._ppb_read(addr, size)

    def _scs_write(self, addr, size, value):
        self._ppb_write(addr, size, value)

    def _scs_word(self, reg):
        if reg in CONSTANT:
            return CONSTANT[reg]
        if 0x010 <= reg < 0x020:                  # SysTick
                                                  # SysTick 타이머
            return super()._scs_read(reg, 4)
        if 0x100 <= reg < 0x380:                  # NVIC_ISER, ICER, ISPR, ICPR, IABR
                                                  # NVIC_ISER, ICER, ISPR, ICPR, IABR 레지스터
            bits = (self.enabled, self.pending, self.active)[(reg >> 8) - 1] & self._irqs
            return bits >> 16 >> 8 * (reg & 0x7F) & M if reg & 0x7F < 0x40 else 0
        if 0x400 <= reg < 0x4F0:
            return self._priorities(reg - 0x400 + 16)
        if reg == 0x004:                          # ICTR: interrupt lines in groups of 32
                                                  # ICTR은 인터럽트 라인을 32개씩 묶는다.
            return self.machine.irqs - 1 >> 5
        if reg == 0x008:
            return self.actlr
        if reg == 0xD04:                          # ICSR
                                                  # ICSR 레지스터
            pending = self.pending
            base = self.ipsr != 0 and not self.active & ~(1 << self.ipsr)
            return ((pending >> NMI & 1) << 31 | (pending >> PENDSV & 1) << 28 | (pending >> SYSTICK & 1) << 26 |
                    (pending >> 16 != 0) << 22 | self._best_pending() << 12 | base << 11 | self.ipsr)
        if reg == 0xD08:
            return self.vtor
        if reg == 0xD0C:
            return 0xFA050000 | self.prigroup << 8
        if reg == 0xD10:
            return self.scr
        if reg == 0xD14:
            return self.ccr
        if 0xD18 <= reg < 0xD24:                  # SHPR1 to SHPR3
                                                  # SHPR1부터 SHPR3까지
            return self._priorities(reg - 0xD18 + 4)
        if reg == 0xD24:
            return sum((bits >> number & 1) << bit
                       for bits, table in ((self.active, SHCSR_ACTIVE), (self.pending, SHCSR_PENDED), (self.enabled, SHCSR_ENABLE))
                       for bit, number in table.items())
        if reg == 0xDFC:
            return self.demcr & ~MON_PEND | (self.pending >> DEBUGMON & 1) << 17
        if self.machine.mpu:
            if reg == 0xD90:
                return MPU_REGIONS << 8
            if reg == 0xD94:
                return self.mpu_ctrl
            if reg == 0xD98:
                return self.mpu_rnr
            if 0xD9C <= reg < 0xDBC:              # RBAR and RASR, and three aliases of the pair
                                                  # RBAR와 RASR 및 이 쌍의 별칭 세 개
                return self.mpu_rasr[self.mpu_rnr] if reg & 4 == 0 else self.mpu_rbar[self.mpu_rnr] | self.mpu_rnr
        return {0xD28: self.cfsr, 0xD2C: self.hfsr, 0xD30: self.dfsr, 0xD34: self.fault_addr, 0xD38: self.fault_addr}.get(reg, 0)

    def _priorities(self, first):
        return sum(self.prio[first + i] << 8 * i for i in range(4))

    def _set_priorities(self, first, size, value):
        for number in range(first, first + size):
            if number < 16 + self.machine.irqs and number not in (7, 8, 9, 10, 13):       # those exceptions do not exist
                # 이 예외들은 존재하지 않는다.
                self.prio[number] = value & self._prio_mask
            value >>= 8

    def _scs_store(self, reg, size, value):
        self.attn = True
        if 0x010 <= reg < 0x020:                  # SysTick
                                                  # SysTick 타이머
            super()._scs_write(reg, 4, value)
        elif 0x100 <= reg < 0x300:                # NVIC_ISER, ICER, ISPR, ICPR
                                                  # NVIC_ISER, ICER, ISPR, ICPR 레지스터
            bits = value << 16 << 8 * (reg & 0x7F) & self._irqs if reg & 0x7F < 0x40 else 0
            if reg < 0x180:
                self.enabled |= bits
            elif reg < 0x200:
                self.enabled &= ~bits
            elif reg < 0x280:
                self._pend(bits)
            else:
                self.pending = self.pending & ~bits | self.lines & bits & ~self.active
        elif 0x400 <= reg < 0x4F0:
            self._set_priorities(reg - 0x400 + 16, size, value)
        elif reg == 0x008:
            self.actlr = value & 7
        elif reg == 0xD04:                        # ICSR: NMIPENDSET, PENDSVSET/CLR, PENDSTSET/CLR
                                                  # ICSR의 NMIPENDSET, PENDSVSET/CLR, PENDSTSET/CLR
            self._pend((value >> 31 & 1) << NMI | (value >> 28 & 1) << PENDSV | (value >> 26 & 1) << SYSTICK)
            self.pending &= ~((value >> 27 & 1) << PENDSV | (value >> 25 & 1) << SYSTICK)
        elif reg == 0xD08:
            size = 128                            # the smallest power of two that holds the table (B3.2.5)
                                                  # 테이블이 들어가는 가장 작은 2의 거듭제곱(B3.2.5)
            while size < 4 * (16 + self.machine.irqs):
                size *= 2
            if value & 0xFFFFFF80 & size - 1:
                self._unpredictable(f"VTOR {value:#010x} is no multiple of {size}, the size of a table for "
                                    f"{self.machine.irqs} interrupts")
            self.vtor = value & 0xFFFFFF80
        elif reg == 0xD0C:
            if value >> 16 == 0x05FA:
                if value & 3:
                    self._unpredictable("AIRCR.VECTRESET or VECTCLRACTIVE without a debugger")
                self.prigroup = value >> 8 & 7
                if value & 4:
                    self.machine.stop('sysresetreq')
        elif reg == 0xD10:
            self.scr = value & 0x16
        elif reg == 0xD14:
            self.ccr = value & (NONBASETHRDENA | USERSETMPEND | UNALIGN_TRP | DIV_0_TRP | BFHFNMIGN | STKALIGN)
        elif 0xD18 <= reg < 0xD24:
            self._set_priorities(reg - 0xD18 + 4, size, value)
        elif reg == 0xD24:
            self.active = self._from_shcsr(self.active, SHCSR_ACTIVE, value)
            self.pending = self._from_shcsr(self.pending, SHCSR_PENDED, value)
            self.enabled = self._from_shcsr(self.enabled, SHCSR_ENABLE, value)
        elif 0xD28 <= reg < 0xD2C:                # the status registers: writing 1 clears a bit
                                                  # 상태 레지스터의 비트에 1을 쓰면 지워진다.
            self.cfsr &= ~(value << 8 * (reg & 3))
        elif reg == 0xD2C:
            self.hfsr &= ~value
        elif reg == 0xD30:
            self.dfsr &= ~value
        elif reg in (0xD34, 0xD38):
            self.fault_addr = value
        elif reg == 0xDFC:
            self.demcr = value & (TRCENA | MON_EN | 0xC07F1)
            self.enabled = self.enabled & ~(1 << DEBUGMON) | (value >> 16 & 1) << DEBUGMON
            self.pending = self.pending & ~(1 << DEBUGMON) | (value >> 17 & 1) << DEBUGMON
            self._cyc_switch()
        elif reg == 0xF00:                        # STIR
                                                  # STIR 레지스터
            self._pend(1 << (value & 0x1FF) + 16 & self._irqs)
        elif self.machine.mpu and 0xD94 <= reg < 0xDBC:
            self._mpu_store(reg, value)

    @staticmethod
    def _from_shcsr(bits, table, value):
        for bit, number in table.items():
            bits = bits & ~(1 << number) | (value >> bit & 1) << number
        return bits

    def _mpu_store(self, reg, value):
        """PMSAv7 (B3.5): regions of 32 bytes and more, eight subregions from 256 bytes on."""
        if reg == 0xD94:
            if value & 3 == 2:
                self._unpredictable("MPU_CTRL.HFNMIENA without ENABLE")
            self.mpu_ctrl = value & 7
        elif reg == 0xD98:
            self._mpu_select(value & 0xFF)
        elif reg & 4:                             # RBAR or an alias: 0xD9C, 0xDA4 + 8 * n ...
                                                  # RBAR 또는 별칭인 0xD9C, 0xDA4 + 8 * n 등
            if value & 0x10:
                self._mpu_select(value & 0xF)
            self.mpu_rbar[self.mpu_rnr] = value & 0xFFFFFFE0
        else:
            size = value >> 1 & 31
            if value & 1 and (size < 4 or size < 7 and value & 0xFF00 or value >> 24 & 7 == 4):
                self._unpredictable(f"MPU_RASR {value:#010x}: a region of less than 32 bytes, subregions in one of less than "
                                    "256 bytes, or AP = 0b100")
            self.mpu_rasr[self.mpu_rnr] = value & 0x173FFF3F
        self._mpu_changed()

    def _mpu_select(self, number):
        if number >= MPU_REGIONS:
            self._unpredictable(f"MPU region number {number}")
        self.mpu_rnr = number


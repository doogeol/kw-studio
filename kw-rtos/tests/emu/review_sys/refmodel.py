"""An independent and deliberately naive ARMv6-M interpreter, used as an oracle for the schedules of kwemu.

Nothing is cached: every instruction is fetched and decoded when it is executed.  Written from the encodings and the
pseudo-code of the architecture manual without looking at the closures of thumb.py.  No exceptions, no special
registers: a program that needs them is outside the model (Unsupported).
"""
M = 0xFFFFFFFF


class Unsupported(Exception):
    pass


class Memory:
    """RAM and ROM as {base: bytearray}; little endian, aligned accesses only."""

    def __init__(self, regions):
        self.regions = {base: bytearray(data) for base, data in regions.items()}

    def _at(self, addr, size):
        for base, data in self.regions.items():
            if base <= addr and addr + size <= base + len(data) and addr % size == 0:
                return data, addr - base
        raise Unsupported(f"access at {addr:#x}")

    def read(self, addr, size):
        data, at = self._at(addr, size)
        return int.from_bytes(data[at:at + size], 'little')

    def write(self, addr, size, value):
        data, at = self._at(addr, size)
        data[at:at + size] = (value % 256 ** size).to_bytes(size, 'little')


def signed(value, bits=32):
    return value - 2 ** bits if value >= 2 ** (bits - 1) else value


class Core:
    def __init__(self, memory, regs, flags=(0, 0, 0, 0)):
        self.mem, self.r = memory, list(regs)
        self.n, self.z, self.c, self.v = flags
        self.asleep, self.busy = False, 0

    def nz(self, value):
        self.n, self.z = value >> 31, int(value == 0)
        return value

    def add(self, a, b, carry=0):
        total = a + b + carry
        self.v = int(signed(a) + signed(b) + carry != signed(total & M))
        self.c = int(total > M)
        return self.nz(total & M)

    def shift(self, kind, value, count):
        for _ in range(count):                    # one bit at a time: slow, and obviously right
                                                  # 한 번에 한 비트씩 처리한다. 느리지만 정확성을 쉽게 확인할 수 있다.
            if kind == 0:
                self.c, value = value >> 31, value << 1 & M
            elif kind == 1:
                self.c, value = value & 1, value >> 1
            elif kind == 2:
                self.c, value = value & 1, value >> 1 | value & 1 << 31
            else:
                self.c, value = value & 1, value >> 1 | (value & 1) << 31
        return self.nz(value)

    def condition(self, cond):
        base = (self.z, self.c, self.n, self.v, self.c and not self.z, self.n == self.v,
                self.n == self.v and not self.z)[cond >> 1]
        return bool(base) != bool(cond & 1)

    def jump(self, target):
        if not target & 1 or target >= 0xF0000000:
            raise Unsupported("interworking branch to an even address, or exception return")
        self.r[15] = target & ~1

    def step(self):
        """Execute one instruction; returns its Cortex-M0 cycle count."""
        r, mem, pc = self.r, self.mem, self.r[15]
        op = mem.read(pc, 2)
        r[15], here = pc + 2, pc + 4
        lo, mid, hi, r8 = op & 7, op >> 3 & 7, op >> 6 & 7, op >> 8 & 7
        imm5, imm8 = op >> 6 & 31, op & 255
        group = op >> 12
        if group < 2 and op >> 11 != 3:                               # shift by immediate
            # 즉시값만큼 시프트한다.
            kind = op >> 11
            r[lo] = self.shift(kind, r[mid], imm5 if kind == 0 else imm5 or 32)
        elif group == 1:                                              # ADDS / SUBS, register or 3-bit immediate
            # 레지스터 또는 3비트 즉시값을 쓰는 ADDS / SUBS
            operand = hi if op & 0x400 else r[hi]
            r[lo] = self.add(r[mid], operand ^ M, 1) if op & 0x200 else self.add(r[mid], operand)
        elif group in (2, 3):                                         # MOVS, CMP, ADDS, SUBS with 8-bit immediate
            # 8비트 즉시값을 쓰는 MOVS, CMP, ADDS, SUBS
            kind = op >> 11 & 3
            if kind == 0:
                r[r8] = self.nz(imm8)
            elif kind == 2:
                r[r8] = self.add(r[r8], imm8)
            else:
                result = self.add(r[r8], imm8 ^ M, 1)
                if kind == 3:
                    r[r8] = result
        elif op >> 10 == 16:
            self.alu(op >> 6 & 15, lo, r[mid])
        elif op >> 10 == 17:                                          # high registers, BX, BLX
            # 상위 레지스터, BX, BLX
            kind, rm, rd = op >> 8 & 3, op >> 3 & 15, op >> 4 & 8 | lo
            value = here if rm == 15 else r[rm]
            if kind == 3:
                if op & 0x80:
                    r[14] = pc + 2 | 1
                self.jump(value)
                return 3
            if kind == 1:
                self.add(r[rd], value ^ M, 1)
                return 1
            value = value if kind == 2 else value + (here if rd == 15 else r[rd]) & M
            r[rd] = value & ~1 if rd == 15 else value & ~3 if rd == 13 else value
            return 3 if rd == 15 else 1
        elif op >> 11 == 9:                                           # LDR literal
            # 리터럴을 읽는 LDR
            r[r8] = mem.read((here & ~3) + 4 * imm8, 4)
            return 2
        elif group == 5:                                              # load / store, register offset
            # 레지스터 오프셋을 쓰는 읽기와 저장
            kind, addr = op >> 9 & 7, r[mid] + r[hi] & M
            size = (4, 2, 1, 1, 4, 2, 1, 2)[kind]
            if kind < 3:
                mem.write(addr, size, r[lo])
            else:
                value = mem.read(addr, size)
                r[lo] = signed(value, 8 * size) & M if kind in (3, 7) else value
            return 2
        elif group in (6, 7, 8):                                      # load / store, immediate offset
            # 즉시값 오프셋을 쓰는 읽기와 저장
            size = {6: 4, 7: 1, 8: 2}[group]
            addr = r[mid] + imm5 * size & M
            if op & 0x800:
                r[lo] = mem.read(addr, size)
            else:
                mem.write(addr, size, r[lo])
            return 2
        elif group == 9:                                              # SP relative
            # SP 기준 상대 주소
            addr = r[13] + 4 * imm8 & M
            if op & 0x800:
                r[r8] = mem.read(addr, 4)
            else:
                mem.write(addr, 4, r[r8])
            return 2
        elif group == 10:                                             # ADR, ADD Rd, SP
            # ADR과 ADD Rd, SP 명령
            r[r8] = ((r[13] if op & 0x800 else here & ~3) + 4 * imm8) & M
        elif group == 11:
            return self.miscellaneous(op, pc)
        elif group == 12:                                             # STMIA, LDMIA
            # STMIA, LDMIA 명령
            regs, addr = [i for i in range(8) if op >> i & 1], r[r8]
            for i in regs:
                if op & 0x800:
                    r[i] = mem.read(addr, 4)
                else:
                    mem.write(addr, 4, r[i])
                addr += 4
            if not op & 0x800 or r8 not in regs:
                r[r8] = addr & M
            return 1 + len(regs)
        elif group == 13:
            if op >> 8 & 15 >= 14:
                raise Unsupported("UDF or SVC")
            if self.condition(op >> 8 & 15):
                r[15] = here + 2 * signed(imm8, 8) & M
                return 3
        elif op >> 11 == 28:
            r[15] = here + 2 * signed(op & 0x7FF, 11) & M
            return 3
        else:
            return self.wide(op, mem.read(pc + 2, 2), pc)
        return 1

    def alu(self, kind, d, y):
        r, x = self.r, self.r[d]
        if kind in (2, 3, 4, 7):                                      # LSLS, LSRS, ASRS, RORS by register
            # 레지스터로 이동량을 정하는 LSLS, LSRS, ASRS, RORS
            r[d] = self.shift({2: 0, 3: 1, 4: 2, 7: 3}[kind], x, y & 255)
        elif kind == 5:
            r[d] = self.add(x, y, self.c)
        elif kind == 6:
            r[d] = self.add(x, y ^ M, self.c)
        elif kind == 8:
            self.nz(x & y)
        elif kind == 9:
            r[d] = self.add(y ^ M, 0, 1)
        elif kind == 10:
            self.add(x, y ^ M, 1)
        elif kind == 11:
            self.add(x, y)
        else:
            r[d] = self.nz({0: x & y, 1: x ^ y, 12: x | y, 13: x * y & M, 14: x & (y ^ M), 15: y ^ M}[kind])

    def miscellaneous(self, op, pc):
        r, mem, kind, lo, mid = self.r, self.mem, op >> 8 & 15, op & 7, op >> 3 & 7
        if kind == 0:
            r[13] = r[13] + (-4 if op & 0x80 else 4) * (op & 0x7F) & M
        elif kind == 2:
            bits = 8 if op & 0x40 else 16
            value = r[mid] % 2 ** bits
            r[lo] = value if op & 0x80 else signed(value, bits) & M
        elif kind in (4, 5):                                          # PUSH
            # PUSH 명령
            regs = [i for i in range(8) if op >> i & 1] + [14] * (kind & 1)
            r[13] = r[13] - 4 * len(regs) & M
            for i, reg in enumerate(regs):
                mem.write(r[13] + 4 * i, 4, r[reg])
            return 1 + len(regs)
        elif kind in (12, 13):                                        # POP
            # POP 명령
            regs = [i for i in range(8) if op >> i & 1]
            for i, reg in enumerate(regs):
                r[reg] = mem.read(r[13] + 4 * i, 4)
            r[13] = r[13] + 4 * len(regs) & M
            if kind == 13:
                r[13] = r[13] + 4 & M
                self.jump(mem.read(r[13] - 4 & M, 4))
                return 5 + len(regs)
            return 1 + len(regs)
        elif kind == 10 and op >> 6 & 3 != 2:
            data = r[mid].to_bytes(4, 'little')
            r[lo] = (int.from_bytes(data, 'big'),
                     int.from_bytes(data[1::-1] + data[:1:-1], 'little'), None,
                     int.from_bytes(data[:2], 'big', signed=True) & M)[op >> 6 & 3]
        elif op in (0xBF00, 0xBF10, 0xBF40):                          # NOP, YIELD, SEV
            # NOP, YIELD, SEV 명령
            pass
        elif op == 0xBF30:                                            # WFI: nothing in this model wakes the core
            # WFI 명령이다. 이 모델에는 코어를 깨울 것이 없다.
            self.asleep = True
            return 2
        else:
            raise Unsupported(f"{op:04x}")
        return 1

    def wide(self, op, second, pc):
        if op == 0xF3BF and second & 0xFF00 == 0x8F00:                # DMB, DSB, ISB
            # DMB, DSB, ISB 명령
            self.r[15] = pc + 4
        elif op >> 11 == 30 and second & 0xD000 == 0xD000:            # BL
            # BL 명령
            s, j1, j2 = op >> 10 & 1, second >> 13 & 1, second >> 11 & 1
            offset = s << 24 | (1 ^ j1 ^ s) << 23 | (1 ^ j2 ^ s) << 22 | (op & 0x3FF) << 12 | (second & 0x7FF) << 1
            self.r[14] = pc + 4 | 1
            self.r[15] = pc + 4 + signed(offset, 25) & M
        else:
            raise Unsupported(f"{op:04x} {second:04x}")
        return 4


def run(cores, schedule, steps):
    """Run in the documented 'lockstep' or 'cycles' schedule; returns the trace [(core, pc)]."""
    trace = []
    for _ in range(steps):
        for index, core in enumerate(cores):
            if core.busy:
                core.busy -= 1
            elif not core.asleep:
                trace.append((index, core.r[15]))
                cycles = core.step()
                if schedule == 'cycles':
                    core.busy = cycles - 1
    return trace


def replay(cores, trace):
    """Execute one instruction per trace entry, in the order of the trace.  Returns the index of the first entry whose
    core is not at the recorded address, or None."""
    for at, (index, pc) in enumerate(trace):
        if cores[index].r[15] != pc or cores[index].asleep:
            return at
        cores[index].step()
    return None

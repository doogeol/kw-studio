"""The arithmetic of ARMv7-M as plain functions, and the state on which the expected effect of an instruction is computed.

Everything here follows the text of the ARMv7-M Architecture Reference Manual (Arm DDI 0403); the chapter is named where a
rule is easy to get wrong.  Nothing here may import the simulator.
"""

M32 = 0xFFFFFFFF
DATA, DATA_SIZE = 0x20001000, 0x400                 # the window of RAM an instruction case may touch
                                                    # 명령 테스트 사례가 접근할 수 있는 RAM 구간
CONDITIONS = ('eq', 'ne', 'cs', 'cc', 'mi', 'pl', 'vs', 'vc', 'hi', 'ls', 'ge', 'lt', 'gt', 'le')


def signed(value, bits=32):
    """The two's complement meaning of the low `bits` bits."""
    value &= (1 << bits) - 1
    return value - (1 << bits) if value >> (bits - 1) else value


def add_carry(a, b, carry):
    """a + b + carry: (result, carry out, signed overflow)."""
    exact = signed(a) + signed(b) + carry
    result = exact & M32
    return result, int((a & M32) + (b & M32) + carry > M32), int(signed(result) != exact)


def shift(value, kind, amount, carry):
    """A shift with its carry out (A7.4.2).  An amount of 0 leaves value and carry alone; amounts go up to 255."""
    if kind == 'rrx':
        return carry << 31 | value >> 1, value & 1
    if amount == 0:
        return value, carry
    if kind == 'lsl':
        wide = value << amount
        return wide & M32, wide >> 32 & 1
    if kind == 'lsr':
        return value >> amount, value >> (amount - 1) & 1
    if kind == 'asr':
        return signed(value) >> amount & M32, signed(value) >> (amount - 1) & 1
    assert kind == 'ror'
    turn = amount % 32
    result = (value >> turn | value << (32 - turn)) & M32
    return result, result >> 31


def expand_immediate(imm12, carry):
    """The modified immediate constants (A5.3.2): (value, carry out), None where the encoding is UNPREDICTABLE."""
    byte = imm12 & 0xFF
    if imm12 >> 10 == 0:
        kind = imm12 >> 8
        if kind and not byte:
            return None
        return (byte, byte << 16 | byte, byte << 24 | byte << 8, byte * 0x01010101)[kind], carry
    return shift(0x80 | imm12 & 0x7F, 'ror', imm12 >> 7, 0)


def saturate(value, low, high):
    """(clamped value, 1 if it had to be clamped)."""
    clamped = min(max(value, low), high)
    return clamped, int(clamped != value)


LOGIC = {'and': lambda a, b: a & b, 'bic': lambda a, b: a & ~b, 'orr': lambda a, b: a | b, 'orn': lambda a, b: a | ~b & M32,
         'eor': lambda a, b: a ^ b, 'mov': lambda a, b: b, 'mvn': lambda a, b: ~b & M32}
LOGIC['tst'], LOGIC['teq'] = LOGIC['and'], LOGIC['eor']
SUMS = {'add': lambda a, b, c: add_carry(a, b, 0), 'adc': add_carry, 'sub': lambda a, b, c: add_carry(a, ~b & M32, 1),
        'sbc': lambda a, b, c: add_carry(a, ~b & M32, c), 'rsb': lambda a, b, c: add_carry(~a & M32, b, 1)}
SUMS['cmp'], SUMS['cmn'] = SUMS['sub'], SUMS['add']
COMPARES = ('tst', 'teq', 'cmp', 'cmn')


class State:
    """What an instruction reads and writes.  `addr` is the address of the instruction, `next` the one that follows."""

    __slots__ = ('r', 'n', 'z', 'c', 'v', 'q', 'it', 'mem', 'rom', 'rom_base', 'addr', 'size', 'next')

    def __init__(self, r, flags, mem, rom=b'', rom_base=0):
        self.r, self.it, self.mem, self.rom, self.rom_base = r, 0, mem, rom, rom_base
        self.n, self.z, self.c, self.v, self.q = (flags >> bit & 1 for bit in (4, 3, 2, 1, 0))

    @property
    def flags(self):
        return self.n << 4 | self.z << 3 | self.c << 2 | self.v << 1 | self.q

    @property
    def xpsr(self):
        """The program status word with T set and the IT bits at 26:25 and 15:10 (B1.4.2)."""
        return self.flags << 27 | 1 << 24 | (self.it & 3) << 25 | self.it >> 2 << 10

    def reg(self, number):
        """An operand: the PC reads as the address of the instruction plus 4."""
        return self.addr + 4 & M32 if number == 15 else self.r[number]

    def put(self, number, value):
        self.r[number] = value & (0xFFFFFFFC if number == 13 else M32)

    def nz(self, result):
        self.n, self.z = result >> 31, int(result == 0)

    def go(self, target):
        """A branch; bit 0 is the T bit and no part of the address."""
        self.next = target & 0xFFFFFFFE

    def alu(self, op, d, a, b, shifter_carry, flags):
        if op in LOGIC:
            result, carry, overflow = LOGIC[op](a, b) & M32, shifter_carry, self.v
        else:
            result, carry, overflow = SUMS[op](a, b, self.c)
        if op not in COMPARES:
            self.put(d, result)
        if flags:
            self.nz(result)
            self.c, self.v = carry, overflow

    def _place(self, address):
        if self.rom_base <= address < self.rom_base + len(self.rom):
            return self.rom, address - self.rom_base
        assert DATA <= address < DATA + DATA_SIZE, f"a case leaves its window: {address:#x}"
        return self.mem, address - DATA

    def load(self, address, size, sign=False):
        memory, at = self._place(address & M32)
        return int.from_bytes(memory[at:at + size], 'little', signed=sign) & M32

    def store(self, address, size, value):
        memory, at = self._place(address & M32)
        assert memory is self.mem
        memory[at:at + size] = (value & (1 << 8 * size) - 1).to_bytes(size, 'little')

    def passes(self):
        """Whether the next instruction is executed: the condition of the IT block (A7.3.1), always outside one."""
        return not self.it or condition(self.it >> 4, self)

    def advance(self):
        self.it = self.it & 0xE0 | self.it << 1 & 0x1F if self.it & 7 else 0


def condition(code, s):
    base = (s.z, s.c, s.n, s.v, s.c and not s.z, s.n == s.v, s.n == s.v and not s.z, True)[code >> 1]
    return bool(base) != bool(code & 1 and code != 15)


def count_leading_zeros(value):
    return 32 - value.bit_length()


def reverse_bits(value):
    return int(f"{value:032b}"[::-1], 2)


def swap_bytes(value, group):
    """The bytes in reverse order within each group of `group` bytes."""
    data = value.to_bytes(4, 'little')
    return int.from_bytes(b''.join(data[i:i + group][::-1] for i in range(0, 4, group)), 'little')


def divide(a, b):
    """Rounds towards zero; a zero divisor gives 0 unless it traps (A7.7.127)."""
    if b == 0:
        return 0
    quotient = abs(a) // abs(b)
    return (quotient if (a < 0) == (b < 0) else -quotient) & M32

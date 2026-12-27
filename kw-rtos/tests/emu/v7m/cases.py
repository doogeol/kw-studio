"""The case table: for every instruction group of ARMv7-M without extensions, instructions with their expected effect.

A case is the text of one instruction (assembled by GNU as, or a raw encoding built here from the encoding diagrams) and a
function effect(state, flags) that changes a spec.State as the manual says.  prepare(state, rng), if a case has one, puts
values into registers that the instruction needs: an address inside the data window, a shift amount.
"""
from .spec import (DATA, DATA_SIZE, M32, condition, count_leading_zeros, divide, expand_immediate, reverse_bits, saturate,
                   shift, signed, swap_bytes)

LOW = tuple(range(8))
ANY = tuple(range(13)) + (14,)                      # what a 32-bit instruction takes everywhere: no SP, no PC
                                                    # 32비트 명령이 어디서나 받는 피연산자다. SP와 PC는 제외한다.
SHIFTS = ('lsl', 'lsr', 'asr', 'ror')
SHIFT_AMOUNTS = (0, 1, 2, 7, 8, 15, 16, 24, 30, 31, 32, 33, 40, 63, 64, 65, 96, 128, 224, 255)
CORNERS = (0, 1, 2, 3, 0x7F, 0x80, 0xFF, 0x100, 0x7FFF, 0x8000, 0xFFFF, 0x10000, 0x7FFFFFFE, 0x7FFFFFFF, 0x80000000, 0x80000001,
           0xFFFF0000, 0xFFFF8000, 0xFFFFFF80, 0xFFFFFFFE, 0xFFFFFFFF, 0x55555555, 0xAAAAAAAA, 0x01020304, 0xF1F2F3F4)


class Case:
    """`sets`: True: the text has an S, False: it has none, 'narrow': the 16-bit form that sets flags outside an IT block
    only.  `size`: the length in bytes the encoding must have.  `it`: may stand inside an IT block."""

    __slots__ = ('name', 'sets', 'width', 'operands', 'effect', 'prepare', 'size', 'it', 'memory')

    def __init__(self, name, operands, effect, *, sets=False, width='.w', prepare=None, it=True, memory=False):
        self.name, self.operands, self.effect, self.sets, self.width = name, operands, effect, sets, width
        self.prepare, self.it, self.memory = prepare, it, memory
        self.size = {'.n': 2, '.w': 4}.get(width)

    def text(self, cond=''):
        s = 's' if self.sets is True or self.sets and not cond else ''
        return f"{self.name}{s}{cond}{self.width} {self.operands}"

    def apply(self, state, in_it=False):
        self.effect(state, self.sets is True or bool(self.sets) and not in_it)


def raw(first, second, effect, **options):
    """A 32-bit instruction by its two halfwords."""
    case = Case('.inst.w', f"{first << 16 | second:#010x}", effect, width='', it=False, **options)
    case.size = 4
    return case


def reg(number):
    return {13: 'sp', 14: 'lr', 15: 'pc'}.get(number, f"r{number}")


def random_word(rng):
    kind = rng.random()
    if kind < 0.45:
        return rng.choice(CORNERS)
    if kind < 0.6:
        return rng.choice(CORNERS) + rng.randrange(-4, 5) & M32
    if kind < 0.7:
        return rng.randrange(256)
    return rng.getrandbits(32)


# ---- data processing -----------------------------------------------------------------------------------------------------
# ---- 데이터 처리

THREE = ('and', 'bic', 'orr', 'orn', 'eor', 'add', 'adc', 'sbc', 'sub', 'rsb')
TESTS = ('tst', 'teq', 'cmp', 'cmn')
MOVES = ('mov', 'mvn')
OPCODES = {'and': 0, 'bic': 1, 'orr': 2, 'orn': 3, 'eor': 4, 'add': 8, 'adc': 10, 'sbc': 11, 'sub': 13, 'rsb': 14,
           'tst': 0, 'teq': 4, 'cmp': 13, 'cmn': 8, 'mov': 2, 'mvn': 3}


def modified_immediates(rng, quick):
    """Each of the 4096 constants once with a MOVS, then every operation with constants of all kinds; raw encodings."""
    def make(op, imm12, d, n, sets):
        def effect(s, flags):
            value, carry = expand_immediate(imm12, s.c)
            s.alu(op, d, 0 if op in MOVES else s.reg(n), value, carry, sets)
        first = 0xF000 | (imm12 >> 11) << 10 | OPCODES[op] << 5 | sets << 4 | (15 if op in MOVES else n)
        return raw(first, (imm12 >> 8 & 7) << 12 | (15 if op in TESTS else d) << 8 | imm12 & 0xFF, effect)

    valid = [imm12 for imm12 in range(4096) if expand_immediate(imm12, 0)]
    for imm12 in valid[::7] if quick else valid:
        yield make('mov', imm12, rng.choice(ANY), 0, 1)
    for op in OPCODES:
        for sets in (1,) if op in TESTS else (0, 1):
            for _ in range(12 if quick else 40):
                yield make(op, rng.choice(valid), rng.choice(ANY), rng.choice(ANY), sets)


def shifted_registers(rng, quick):
    def make(op, sets, kind, amount):
        d, n, m = (rng.choice(ANY) for _ in range(3))

        def effect(s, flags):
            value, carry = shift(s.r[m], kind, amount, s.c)
            s.alu(op, d, s.r[n], value, carry, flags or op in TESTS)
        operands = [reg(d)] * (op not in TESTS) + [reg(n)] * (op not in MOVES) + [reg(m)]
        if kind == 'rrx':
            operands.append('rrx')
        elif amount:
            operands.append(f"{kind} #{amount}")
        if op == 'mov' and (kind == 'rrx' or amount):   # MOV with a shift has the name of the shift
                                                        # 시프트가 있는 MOV는 해당 시프트의 이름을 쓴다.
            return Case(kind, ', '.join([reg(d), reg(m)] + [f"#{amount}"] * (kind != 'rrx')), effect, sets=sets)
        return Case(op, ', '.join(operands), effect, sets=sets)

    forms = [('lsl', 0), ('rrx', 0)] + [(kind, amount) for kind in SHIFTS for amount in range(1, 33)
                                        if amount < 32 or kind in ('lsr', 'asr')]
    for op in THREE + TESTS + MOVES:
        for sets in (False,) if op in TESTS else (False, True):
            for kind, amount in rng.sample(forms, 10) + forms[:2] if quick else rng.sample(forms, 40) + forms[:2]:
                yield make(op, sets, kind, amount)


def shifts_by_register(rng, quick):
    def make(kind, narrow):
        n, m = (rng.choice(LOW if narrow else ANY) for _ in range(2))
        d = n if narrow else rng.choice(ANY)

        def effect(s, flags):
            value, carry = shift(s.r[n], kind, s.r[m] & 0xFF, s.c)
            s.alu('mov', d, 0, value, carry, flags)

        def prepare(s, rng):
            s.r[m] = rng.getrandbits(24) << 8 | rng.choice(SHIFT_AMOUNTS)
        return Case(kind, f"{reg(d)}, {reg(n)}, {reg(m)}", effect, sets='narrow' if narrow else rng.random() < 0.7,
                    width='.n' if narrow else '.w', prepare=prepare)
    for kind in SHIFTS:
        for narrow in (True, False):
            for _ in range(8 if quick else 24):
                yield make(kind, narrow)


def narrow_alu(rng, quick):
    """The 16-bit forms.  Those with low registers set the flags outside an IT block and leave them alone inside one."""
    repeat = 3 if quick else 10
    for _ in range(repeat):
        for kind in SHIFTS[:3]:
            d, m, amount = rng.choice(LOW), rng.choice(LOW), rng.choice((1, 2, 15, 16, 31, 31 if kind == 'lsl' else 32))
            yield Case(kind, f"{reg(d)}, {reg(m)}, #{amount}", lambda s, f, k=kind, d=d, m=m, a=amount:
                       s.alu('mov', d, 0, *shift(s.r[m], k, a, s.c), f), sets='narrow', width='.n')
        for op in ('add', 'sub'):
            d, n, m, small, byte = *(rng.choice(LOW) for _ in range(3)), rng.randrange(8), rng.randrange(256)
            yield Case(op, f"{reg(d)}, {reg(n)}, {reg(m)}", lambda s, f, op=op, d=d, n=n, m=m:
                       s.alu(op, d, s.r[n], s.r[m], 0, f), sets='narrow', width='.n')
            yield Case(op, f"{reg(d)}, {reg(n)}, #{small}", lambda s, f, op=op, d=d, n=n, i=small:
                       s.alu(op, d, s.r[n], i, 0, f), sets='narrow', width='.n')
            yield Case(op, f"{reg(d)}, #{byte}", lambda s, f, op=op, d=d, i=byte:
                       s.alu(op, d, s.r[d], i, 0, f), sets='narrow', width='.n')
            words = 4 * rng.randrange(128)
            yield Case(op, f"sp, #{words}", lambda s, f, op=op, i=words: s.alu(op, 13, s.r[13], i, 0, False), width='.n')
        for op in ('and', 'eor', 'adc', 'sbc', 'orr', 'bic'):
            d, m = rng.choice(LOW), rng.choice(LOW)
            yield Case(op, f"{reg(d)}, {reg(m)}", lambda s, f, op=op, d=d, m=m:
                       s.alu(op, d, s.r[d], s.r[m], s.c, f), sets='narrow', width='.n')
        d, m, byte = rng.choice(LOW), rng.choice(LOW), rng.randrange(256)
        yield Case('mvn', f"{reg(d)}, {reg(m)}", lambda s, f, d=d, m=m: s.alu('mvn', d, 0, s.r[m], s.c, f), sets='narrow', width='.n')
        yield Case('rsb', f"{reg(d)}, {reg(m)}, #0", lambda s, f, d=d, m=m: s.alu('rsb', d, s.r[m], 0, 0, f), sets='narrow', width='.n')
        yield Case('mov', f"{reg(d)}, #{byte}", lambda s, f, d=d, i=byte: s.alu('mov', d, 0, i, s.c, f), sets='narrow', width='.n')
        yield Case('movs', f"{reg(d)}, {reg(m)}", lambda s, f, d=d, m=m: s.alu('mov', d, 0, s.r[m], s.c, True), width='.n', it=False)
        yield Case('cmp', f"{reg(d)}, #{byte}", lambda s, f, d=d, i=byte: s.alu('cmp', 0, s.r[d], i, 0, True), width='.n')
        for op in ('tst', 'cmp', 'cmn'):
            d, m = rng.choice(LOW), rng.choice(LOW)
            yield Case(op, f"{reg(d)}, {reg(m)}", lambda s, f, op=op, d=d, m=m: s.alu(op, 0, s.r[d], s.r[m], s.c, True), width='.n')
        # High registers: never the flags, except for CMP; the PC as the source is this instruction plus 4.
        # 상위 레지스터를 쓰면 CMP만 플래그를 바꾼다. 원본 피연산자가 PC이면 현재 명령 주소에 4를 더한 값이다.
        d, m = rng.choice(tuple(range(8, 15))), rng.choice(range(16))
        yield Case('mov', f"{reg(d)}, {reg(m)}", lambda s, f, d=d, m=m: s.put(d, s.reg(m)), width='.n')
        yield Case('add', f"{reg(d)}, {reg(m)}", lambda s, f, d=d, m=m: s.put(d, s.r[d] + s.reg(m)), width='.n')
        n, m = rng.choice((8, 9, 10, 11, 12, 14)), rng.choice(ANY)
        yield Case('cmp', f"{reg(n)}, {reg(m)}", lambda s, f, n=n, m=m: s.alu('cmp', 0, s.r[n], s.r[m], 0, True), width='.n')
        # Addresses from SP and PC.
        # SP와 PC 기준 주소다.
        d, words = rng.choice(LOW), 4 * rng.randrange(256)
        yield Case('add', f"{reg(d)}, sp, #{words}", lambda s, f, d=d, i=words: s.put(d, s.r[13] + i), width='.n')
        yield Case('add', f"{reg(d)}, pc, #{words}", lambda s, f, d=d, i=words: s.put(d, (s.addr + 4 & ~3) + i), width='.n')


def plain_immediates(rng, quick):
    """ADDW, SUBW, ADR, MOVW, MOVT: no flags; and SP as the first operand of the ordinary forms."""
    for _ in range(8 if quick else 40):
        d, n, imm12, imm16 = rng.choice(ANY), rng.choice(ANY + (13,)), rng.randrange(4096), rng.getrandbits(16)
        for name, sign in ('addw', 1), ('subw', -1):
            yield Case(name, f"{reg(d)}, {reg(n)}, #{imm12}", lambda s, f, d=d, n=n, i=sign * imm12: s.put(d, s.r[n] + i), width='')
            yield Case(name, f"{reg(d)}, pc, #{imm12}", lambda s, f, d=d, i=sign * imm12: s.put(d, (s.addr + 4 & ~3) + i), width='')
        yield Case('movw', f"{reg(d)}, #{imm16}", lambda s, f, d=d, i=imm16: s.put(d, i), width='')
        yield Case('movt', f"{reg(d)}, #{imm16}", lambda s, f, d=d, i=imm16: s.put(d, i << 16 | s.r[d] & 0xFFFF), width='')
        words = 4 * rng.randrange(64)
        yield Case('add', f"sp, sp, #{words}", lambda s, f, i=words: s.alu('add', 13, s.r[13], i, 0, f), sets=rng.random() < 0.5)
        yield Case('sub', f"{reg(d)}, sp, #{words}", lambda s, f, d=d, i=words: s.alu('sub', d, s.r[13], i, 0, f), sets=True)
        m, amount = rng.choice(ANY), rng.randrange(4)
        yield Case('add', f"sp, sp, {reg(m)}, lsl #{amount}", lambda s, f, m=m, a=amount: s.put(13, s.r[13] + (s.r[m] << a)),
                   prepare=lambda s, rng, m=m: s.r.__setitem__(m, s.r[m] & ~3))


# ---- bit fields, saturation, extension, multiplication, division ------------------------------------------------------------
# ---- 비트 필드, 포화, 확장, 곱셈, 나눗셈

def bit_fields(rng, quick):
    shapes = [(0, 1), (0, 32), (31, 1), (0, 8), (8, 8), (16, 16), (1, 31), (7, 13)]
    shapes += [(low, rng.randrange(1, 33 - low)) for low in range(32)]
    for low, width in shapes[:12] if quick else shapes * 3:
        d, n, mask = rng.choice(ANY), rng.choice(ANY), (1 << width) - 1
        tail = f"#{low}, #{width}"
        yield Case('ubfx', f"{reg(d)}, {reg(n)}, {tail}", lambda s, f, d=d, n=n, l=low, k=mask: s.put(d, s.r[n] >> l & k), width='')
        yield Case('sbfx', f"{reg(d)}, {reg(n)}, {tail}",
                   lambda s, f, d=d, n=n, l=low, w=width: s.put(d, signed(s.r[n] >> l, w)), width='')
        yield Case('bfi', f"{reg(d)}, {reg(n)}, {tail}",
                   lambda s, f, d=d, n=n, l=low, k=mask: s.put(d, s.r[d] & ~(k << l) | (s.r[n] & k) << l), width='')
        yield Case('bfc', f"{reg(d)}, {tail}", lambda s, f, d=d, l=low, k=mask: s.put(d, s.r[d] & ~(k << l)), width='')


def saturation(rng, quick):
    """Q is set when the value does not fit and never cleared by these instructions."""
    def make(name, bits, kind, amount):
        d, n = rng.choice(ANY), rng.choice(ANY)
        low, high = (-(1 << bits - 1), (1 << bits - 1) - 1) if name == 'ssat' else (0, (1 << bits) - 1)

        def effect(s, flags):
            value, clamped = saturate(signed(shift(s.r[n], kind, amount, 0)[0]), low, high)
            s.put(d, value)
            s.q |= clamped
        return Case(name, f"{reg(d)}, #{bits}, {reg(n)}" + (f", {kind} #{amount}" if amount else ''), effect, width='')
    for name, bits in [('ssat', bits) for bits in range(1, 33)] + [('usat', bits) for bits in range(32)]:
        yield make(name, bits, 'lsl', 0)
        for _ in range(1 if quick else 4):
            yield make(name, bits, rng.choice(('lsl', 'asr')), rng.randrange(1, 32))


def extensions(rng, quick):
    for _ in range(4 if quick else 16):
        for name, bits in ('sxtb', 8), ('uxtb', 8), ('sxth', 16), ('uxth', 16):
            convert = (lambda v, b=bits: signed(v, b)) if name[0] == 's' else (lambda v, b=bits: v & (1 << b) - 1)
            d, m, turn = rng.choice(ANY), rng.choice(ANY), rng.choice((0, 8, 16, 24))
            yield Case(name, f"{reg(d)}, {reg(m)}" + (f", ror #{turn}" if turn else ''),
                       lambda s, f, d=d, m=m, t=turn, c=convert: s.put(d, c(shift(s.r[m], 'ror', t, 0)[0])))
            d, m = rng.choice(LOW), rng.choice(LOW)
            yield Case(name, f"{reg(d)}, {reg(m)}", lambda s, f, d=d, m=m, c=convert: s.put(d, c(s.r[m])), width='.n')
        for name, function in (('rev', lambda v: swap_bytes(v, 4)), ('rev16', lambda v: swap_bytes(v, 2)),
                               ('revsh', lambda v: signed(swap_bytes(v, 2), 16)), ('rbit', reverse_bits),
                               ('clz', count_leading_zeros)):
            for width, registers in ('.w', ANY), ('.n', LOW):
                if width == '.w' or name.startswith('rev'):
                    d, m = rng.choice(registers), rng.choice(registers)
                    yield Case(name, f"{reg(d)}, {reg(m)}", lambda s, f, d=d, m=m, g=function: s.put(d, g(s.r[m])),
                               width='' if name in ('rbit', 'clz') else width)


def multiplication(rng, quick):
    def long(name, low, high, n, m):
        def effect(s, flags):
            a, b = (signed(s.r[n]), signed(s.r[m])) if name[0] == 's' else (s.r[n], s.r[m])
            total = a * b + ((s.r[high] << 32 | s.r[low]) if name.endswith('mlal') else 0)
            s.put(low, total)
            s.put(high, total >> 32)
        return Case(name, f"{reg(low)}, {reg(high)}, {reg(n)}, {reg(m)}", effect, width='')

    def muls(s, flags, d, n):
        result = s.r[d] * s.r[n] & M32
        s.put(d, result)
        if flags:
            s.nz(result)                            # C and V keep their values (A7.7.84)
                                                    # C와 V는 기존 값을 유지한다(A7.7.84).

    for _ in range(6 if quick else 24):
        d, n, m, a = (rng.choice(ANY) for _ in range(4))
        yield Case('mul', f"{reg(d)}, {reg(n)}, {reg(m)}", lambda s, f, d=d, n=n, m=m: s.put(d, s.r[n] * s.r[m]))
        yield Case('mla', f"{reg(d)}, {reg(n)}, {reg(m)}, {reg(a)}",
                   lambda s, f, d=d, n=n, m=m, a=a: s.put(d, s.r[a] + s.r[n] * s.r[m]), width='')
        yield Case('mls', f"{reg(d)}, {reg(n)}, {reg(m)}, {reg(a)}",
                   lambda s, f, d=d, n=n, m=m, a=a: s.put(d, s.r[a] - s.r[n] * s.r[m]), width='')
        yield Case('udiv', f"{reg(d)}, {reg(n)}, {reg(m)}", lambda s, f, d=d, n=n, m=m: s.put(d, divide(s.r[n], s.r[m])), width='')
        yield Case('sdiv', f"{reg(d)}, {reg(n)}, {reg(m)}",
                   lambda s, f, d=d, n=n, m=m: s.put(d, divide(signed(s.r[n]), signed(s.r[m]))), width='')
        d, n = rng.choice(LOW), rng.choice(LOW)
        yield Case('mul', f"{reg(d)}, {reg(n)}, {reg(d)}", lambda s, f, d=d, n=n: muls(s, f, d, n), sets='narrow', width='.n')
        for name in ('umull', 'smull', 'umlal', 'smlal'):
            low, high = rng.sample(ANY, 2)
            yield long(name, low, high, rng.choice(ANY), rng.choice(ANY))

    def smallest(s, rng):
        s.r[1], s.r[2] = 0x80000000, M32
    yield Case('sdiv', "r0, r1, r2", lambda s, f: s.put(0, 0x80000000), width='', prepare=smallest)
    yield Case('udiv', "r0, r1, r2", lambda s, f: s.put(0, 0), width='', prepare=lambda s, rng: s.r.__setitem__(2, 0))


# ---- loads and stores --------------------------------------------------------------------------------------------------------
# ---- 메모리 읽기와 저장

KINDS = {'ldr': (4, False), 'ldrb': (1, False), 'ldrh': (2, False), 'ldrsb': (1, True), 'ldrsh': (2, True),
         'str': (4, None), 'strb': (1, None), 'strh': (2, None)}        # size, sign of a load; None: a store
             # 크기와 읽을 값의 부호다. None이면 저장한다.


def window_address(rng, align=1, room=64):
    """An address in the middle of the data window, a multiple of `align`."""
    return DATA + rng.randrange(room, DATA_SIZE - room) // align * align


def transfer(s, name, t, address):
    size, sign = KINDS[name.removesuffix('t')]      # LDRT and the like: unprivileged, otherwise the same
                                                    # LDRT 계열은 비특권 접근이라는 점 외에는 같다.
    if sign is None:
        s.store(address, size, s.r[t])
    else:
        s.put(t, s.load(address, size, sign))


def single_transfers(rng, quick):
    """Every size with every address form.  Accesses that are not aligned are legal for all of them (A3.2.1)."""
    def indexed(name, form, width, registers, offsets, align=1):
        def make():
            t, offset = rng.choice(registers), rng.choice(offsets)
            n = 13 if registers is SP_BASE else rng.choice([r for r in (LOW if registers is LOW else ANY + (13,)) if r != t])
            data = rng.choice(LOW) if registers is SP_BASE else t

            def effect(s, flags):
                base = s.r[n]
                if 'post' in form:
                    transfer(s, name, data, base)
                else:
                    transfer(s, name, data, base + offset)
                if form != 'plain':
                    s.put(n, base + offset)

            def prepare(s, rng):
                target = window_address(rng, 4 if n == 13 and form == 'post' else align)
                base = target if form == 'post' else target - offset
                s.r[n] = base & ~3 if n == 13 else base & M32
            operand = {'plain': f"[{reg(n)}, #{offset}]", 'pre': f"[{reg(n)}, #{offset}]!", 'post': f"[{reg(n)}], #{offset}"}[form]
            return Case(name, f"{reg(data)}, {operand}", effect, width=width, prepare=prepare, memory=True)
        return make

    def by_register(name, narrow):
        t, n, m = rng.sample(LOW if narrow else ANY, 3)
        amount = 0 if narrow else rng.randrange(4)
        scale = f", lsl #{amount}" if amount else ''

        def prepare(s, rng):
            s.r[m] = rng.choice((rng.randrange(64), random_word(rng)))
            s.r[n] = window_address(rng) - (s.r[m] << amount) & M32         # the sum wraps around
                # 합이 범위를 넘어 한 바퀴 돈다.
        return Case(name, f"{reg(t)}, [{reg(n)}, {reg(m)}{scale}]", lambda s, f: transfer(s, name, t, s.r[n] + (s.r[m] << amount)),
                    width='.n' if narrow else '.w', prepare=prepare, memory=True)

    def literal(name, offset, narrow):
        t = rng.choice(LOW if narrow else ANY)
        return Case(name, f"{reg(t)}, [pc, #{offset}]", lambda s, f: transfer(s, name, t, (s.addr + 4 & ~3) + offset),
                    width='.n' if narrow else '.w', memory=True)

    SP_BASE = (13,)
    for name, (size, sign) in KINDS.items():
        for _ in range(3 if quick else 12):
            yield indexed(name, 'plain', '.w', ANY, (0, 1, 2, 3, 4, 255, 256, 1023, 4092, 4095, rng.randrange(4096)))()
            yield indexed(name, 'plain', '.w', ANY, (-1, -2, -4, -128, -255, -rng.randrange(1, 256)))()
            for form in 'pre', 'post':
                yield indexed(name, form, '.w', ANY, (1, 4, 255, -1, -4, -255, 4 * rng.randrange(1, 64), rng.randrange(-255, 0)))()
            yield indexed(name + 't', 'plain', '.w', ANY, (0, 1, 4, 255, rng.randrange(256)))()
            yield by_register(name, True)
            yield by_register(name, False)
            if sign is not True:
                yield indexed(name, 'plain', '.n', LOW, tuple(range(0, 32 * size, size)))()
        if size == 4:
            for _ in range(4 if quick else 12):
                yield indexed(name, 'plain', '.n', SP_BASE, tuple(range(0, 1024, 4)))()
        if sign is not None:
            for offset in (0, 1, 2, 3, 4, 7, 128, -1, -2, -3, -4, -8, -127):
                yield literal(name, offset, False)
        if name == 'ldr':
            for offset in (0, 4, 8, 64, 1020):
                yield literal(name, offset, True)
    yield Case('ldr', "sp, [r1, #4]", lambda s, f: s.put(13, s.load(s.r[1] + 4, 4)), memory=True, prepare=aligned_word)
    for operands in "[r1, #4]", "[r1, #-4]", "[r1, r2, lsl #1]":
        yield Case('pld', operands, lambda s, f: None, width='', prepare=lambda s, rng: s.r.__setitem__(1, window_address(rng)))


def aligned_word(s, rng):
    s.r[1] = window_address(rng, 4)
    s.store(s.r[1] + 4, 4, DATA + 4 * rng.randrange(DATA_SIZE // 4))


def double_transfers(rng, quick):
    for _ in range(8 if quick else 40):
        for name in 'ldrd', 'strd':
            for form in 'plain', 'pre', 'post':
                t, t2, n = rng.sample(ANY, 3)
                offset = 4 * rng.randrange(-255, 256) or 4

                def effect(s, flags, name=name, form=form, t=t, t2=t2, n=n, offset=offset):
                    base = s.r[n]
                    address = base if form == 'post' else base + offset
                    if name == 'ldrd':
                        s.put(t, s.load(address, 4))
                        s.put(t2, s.load(address + 4, 4))
                    else:
                        s.store(address, 4, s.r[t])
                        s.store(address + 4, 4, s.r[t2])
                    if form != 'plain':
                        s.put(n, base + offset)

                def prepare(s, rng, form=form, n=n, offset=offset):
                    s.r[n] = window_address(rng, 4) - (0 if form == 'post' else offset) & M32
                operand = {'plain': f"[{reg(n)}, #{offset}]", 'pre': f"[{reg(n)}, #{offset}]!", 'post': f"[{reg(n)}], #{offset}"}[form]
                yield Case(name, f"{reg(t)}, {reg(t2)}, {operand}", effect, width='', prepare=prepare, memory=True)


def multiple_transfers(rng, quick):
    """LDM and STM in both directions, PUSH and POP; the lowest register is at the lowest address."""
    def make(name, n, registers, writeback, width, down):
        registers = sorted(registers)

        def effect(s, flags):
            base, size = s.r[n], 4 * len(registers)
            address = base - size if down else base
            for i, r in enumerate(registers):
                if name in ('ldmia', 'ldmdb', 'pop'):
                    s.put(r, s.load(address + 4 * i, 4))
                else:
                    s.store(address + 4 * i, 4, s.r[r])
            if writeback:
                s.put(n, base - size if down else base + size)

        def prepare(s, rng):
            s.r[n] = window_address(rng, 4)
        listed = '{' + ', '.join(map(reg, registers)) + '}'
        operands = listed if name in ('push', 'pop') else f"{reg(n)}{'!' if writeback else ''}, {listed}"
        return Case(name, operands, effect, width=width, prepare=prepare, memory=True)

    for _ in range(6 if quick else 30):
        for name in 'ldmia', 'ldmdb', 'stmia', 'stmdb':
            for writeback in False, True:
                n = rng.choice(ANY)
                others = [r for r in ANY if r != n]
                yield make(name, n, rng.sample(others, rng.randrange(2, 14)), writeback, '.w', name.endswith('db'))
        n = rng.choice(LOW)
        others = [r for r in LOW if r != n]
        yield make('ldmia', n, rng.sample(others, rng.randrange(1, 8)), True, '.n', False)
        yield make('ldmia', n, rng.sample(others, rng.randrange(1, 7)) + [n], False, '.n', False)
        yield make('stmia', n, rng.sample(others, rng.randrange(1, 8)), True, '.n', False)
        yield make('stmia', n, [n] + [r for r in LOW if r > n], True, '.n', False)      # the old base is stored
            # 이전 기준 주소가 저장된다.
        yield make('push', 13, rng.sample(LOW, rng.randrange(1, 8)) + rng.choice(([], [14])), True, '.n', True)
        yield make('pop', 13, rng.sample(LOW, rng.randrange(1, 9)), True, '.n', False)
        yield make('push', 13, rng.sample(ANY, rng.randrange(2, 14)), True, '.w', True)
        yield make('pop', 13, rng.sample(ANY, rng.randrange(2, 14)), True, '.w', False)
        t = rng.choice(ANY)
        yield Case('str', f"{reg(t)}, [sp, #-4]!", lambda s, f, t=t: (s.store(s.r[13] - 4, 4, s.r[t]), s.put(13, s.r[13] - 4)),
                   prepare=lambda s, rng: s.put(13, window_address(rng, 4)), memory=True)


# ---- branches ------------------------------------------------------------------------------------------------------------------
# ---- 분기

def wide_branch(offset, link):
    """Encodings T4 of B and T1 of BL: 25 bits, two of them mixed with the sign (A7.7.12)."""
    bits = offset >> 1 & 0xFFFFFF
    s, i1, i2 = bits >> 23, bits >> 22 & 1, bits >> 21 & 1
    return 0xF000 | s << 10 | bits >> 11 & 0x3FF, \
        0x9000 | link << 14 | (i1 ^ s ^ 1) << 13 | (i2 ^ s ^ 1) << 11 | bits & 0x7FF


def branches(rng, quick):
    def branch(offset, link=False, code=None):
        def effect(s, flags):
            if code is None or condition(code, s):
                if link:
                    s.r[14] = s.next | 1
                s.go(s.addr + 4 + offset)
        return effect
    far = (0, 2, -4, 0x1000, -0x1000, 0x3FFFFE, 0x400000, 0x7FFFFE, 0x800000, 0xFFFFFE, -0x400000, -0x800000, -0x1000000)
    for offset in far + tuple(rng.randrange(-1 << 23, 1 << 23) * 2 for _ in range(10 if quick else 60)):
        for link in False, True:
            yield raw(*wide_branch(offset, link), branch(offset, link))
    for code in range(14):
        for offset in (254, -256, 0, rng.randrange(-128, 128) * 2):
            case = Case('.inst.n', f"{0xD000 | code << 8 | offset >> 1 & 0xFF:#06x}", branch(offset, code=code), width='', it=False)
            case.size = 2
            yield case
        for offset in (0xFFFFE, -0x100000, 0x7FFFE, 0x3FFFE, rng.randrange(-1 << 19, 1 << 19) * 2):
            bits = offset >> 1 & 0xFFFFF                                    # S:J2:J1:imm6:imm11, no mixing here
                # S:J2:J1:imm6:imm11 순이며 여기서는 섞지 않는다.
            yield raw(0xF000 | bits >> 19 << 10 | code << 6 | bits >> 11 & 0x3F,
                      0x8000 | (bits >> 17 & 1) << 13 | (bits >> 18 & 1) << 11 | bits & 0x7FF, branch(offset, code=code))
    for offset in (2046, -2048, 0, rng.randrange(-1024, 1024) * 2):
        case = Case('.inst.n', f"{0xE000 | offset >> 1 & 0x7FF:#06x}", branch(offset), width='', it=False)
        case.size = 2
        yield case
    for m in ANY:
        def target(s, rng, m=m):
            s.r[m] = random_word(rng) & 0x1FFFFFFE | 1
        yield Case('bx', reg(m), lambda s, f, m=m: s.go(s.r[m]), width='', prepare=target)

        def link_to(s, flags, m=m):
            destination, s.r[14] = s.r[m], s.next | 1
            s.go(destination)
        yield Case('blx', reg(m), link_to, width='', prepare=target)
        yield Case('mov', f"pc, {reg(m)}", lambda s, f, m=m: s.go(s.r[m]), width='.n', prepare=target)
        yield Case('add', f"pc, {reg(m)}", lambda s, f, m=m: s.go(s.addr + 4 + s.r[m] & M32), width='.n', prepare=target)
    for name, taken_if_zero in ('cbz', True), ('cbnz', False):
        for n in LOW:
            offset = rng.choice((0, 2, 64, 126, rng.randrange(64) * 2))
            first = 0xB100 | (not taken_if_zero) << 11 | (offset >> 6) << 9 | (offset >> 1 & 31) << 3 | n

            def compare(s, flags, n=n, offset=offset, zero=taken_if_zero):
                if (s.r[n] == 0) == zero:
                    s.go(s.addr + 4 + offset)
            case = Case('.inst.n', f"{first:#06x}", compare, width='', it=False,
                        prepare=lambda s, rng, n=n: s.r.__setitem__(n, rng.choice((0, 0, 1, 0x80000000, 0x100))))
            case.size = 2
            yield case
    for name, size in ('tbb', 1), ('tbh', 2):
        for _ in range(4 if quick else 20):
            n, m = rng.sample(ANY, 2)

            def table(s, rng, n=n, m=m, size=size):
                s.r[m] = rng.randrange(32)
                s.r[n] = window_address(rng, size, 128)
            tail = ', lsl #1' if size == 2 else ''
            yield Case(name, f"[{reg(n)}, {reg(m)}{tail}]", lambda s, f, n=n, m=m, size=size:
                       s.go(s.addr + 4 + 2 * s.load(s.r[n] + size * s.r[m], size)), width='', prepare=table, memory=True)
            yield Case(name, f"[pc, {reg(m)}{tail}]", lambda s, f, m=m, size=size:
                       s.go(s.addr + 4 + 2 * s.load(s.addr + 4 + size * s.r[m], size)), width='', it=False,
                       prepare=lambda s, rng, m=m: s.r.__setitem__(m, rng.randrange(16)))

    def code_pointer(s, rng, offset):
        s.r[1] = window_address(rng, 4)
        s.store(s.r[1] + offset, 4, rng.randrange(1 << 28) * 2 | 1)
    for operands, offset, step in ("[r1]", 0, 0), ("[r1, #12]", 12, 0), ("[r1, #-8]!", -8, -8), ("[r1], #20", 0, 20):
        def jump(s, flags, offset=offset, step=step):
            s.go(s.load(s.r[1] + offset, 4))
            s.r[1] += step
        yield Case('ldr', f"pc, {operands}", jump, width='.w', memory=True, prepare=lambda s, rng, o=offset: code_pointer(s, rng, o))
    for name, operands, first, count, down in (
            ('ldmia', "r1!, {r2, r3, pc}", 2, 3, 0), ('ldmdb', "r1!, {r2, r3, pc}", 2, 3, 1)):
        def load_all(s, flags, down=down, operands=operands):
            base = s.r[1] - 12 * down
            s.r[2], s.r[3] = s.load(base, 4), s.load(base + 4, 4)
            s.go(s.load(base + 8, 4))
            s.r[1] = base if down else base + 12
        yield Case(name, operands, load_all, memory=True, prepare=lambda s, rng, d=down: code_pointer(s, rng, -4 if d else 8))
    for width, listed, registers in ('.n', "{r0, r5, pc}", (0, 5)), ('.w', "{r4, r11, pc}", (4, 11)):
        def pop(s, flags, registers=registers):
            for i, r in enumerate(registers):
                s.r[r] = s.load(s.r[13] + 4 * i, 4)
            s.go(s.load(s.r[13] + 8, 4))
            s.r[13] += 12

        def stack(s, rng):
            s.r[13] = window_address(rng, 4)
            s.store(s.r[13] + 8, 4, rng.randrange(1 << 28) * 2 | 1)
        yield Case('pop', listed, pop, width=width, memory=True, prepare=stack)


# ---- IT, status registers, hints ------------------------------------------------------------------------------------------------
# ---- IT, 상태 레지스터, 힌트

def it_blocks(rng, quick):
    """The state after IT itself; the 16 mask values with each condition.  AL takes no E, as that would be 'never'."""
    for code in range(15):
        for mask in range(1, 16):
            if code == 14 and bin(mask).count('1') != 1:
                continue

            def enter(s, flags, value=code << 4 | mask):
                s.it = value
            case = Case('.inst.n', f"{0xBF00 | code << 4 | mask:#06x}", enter, width='', it=False)
            case.size = 2
            yield case


def status_registers(rng, quick):
    for r in ANY:
        def write(s, flags, r=r):
            value = s.r[r]
            s.n, s.z, s.c, s.v, s.q = (value >> bit & 1 for bit in (31, 30, 29, 28, 27))
        yield Case('msr', f"apsr_nzcvq, {reg(r)}", write, width='')
        for name in 'apsr', 'xpsr', 'eapsr':        # T and IT read as zero, the exception number is 0 in Thread mode
                                                    # T와 IT는 읽으면 0이며 스레드 모드에서는 예외 번호가 0이다.
            yield Case('mrs', f"{reg(r)}, {name}", lambda s, f, r=r: s.put(r, s.flags << 27), width='')
        for name in 'ipsr', 'epsr', 'iepsr', 'primask', 'basepri', 'faultmask', 'control':
            yield Case('mrs', f"{reg(r)}, {name}", lambda s, f, r=r: s.put(r, 0), width='')
        yield Case('mrs', f"{reg(r)}, msp", lambda s, f, r=r: s.put(r, s.r[13]), width='')
        yield Case('msr', f"msp, {reg(r)}", lambda s, f, r=r: s.put(13, s.r[r]), width='',
                   prepare=lambda s, rng, r=r: s.r.__setitem__(r, s.r[r] & ~3))


def hints(rng, quick):
    for name, width in (('nop', '.n'), ('nop', '.w'), ('yield', '.n'), ('yield', '.w'), ('sev', '.n'), ('sev', '.w'),
                        ('dmb', ''), ('dsb', ''), ('isb', ''), ('clrex', ''), ('dbg #3', '')):
        yield Case(name, '', lambda s, f: None, width=width, it=name not in ('isb', 'dbg #3'))


GROUPS = {'modified immediates': modified_immediates, 'shifted registers': shifted_registers, 'shifts by a register': shifts_by_register,
          '16-bit arithmetic': narrow_alu, 'plain immediates': plain_immediates, 'bit fields': bit_fields, 'saturation': saturation,
          'extension and reversal': extensions, 'multiplication and division': multiplication, 'single transfers': single_transfers,
          'double transfers': double_transfers, 'multiple transfers': multiple_transfers, 'branches': branches, 'IT': it_blocks,
          'status registers': status_registers, 'hints and barriers': hints}

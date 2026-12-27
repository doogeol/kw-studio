"""Which Thumb encodings a Cortex-M3 has: ARMv7-M without the DSP and the floating-point extension (A5.2, A5.3).

classify() returns VALID, UNDEFINED, NO_COPROCESSOR, or None where the manual says UNPREDICTABLE, where a field that should
be zero or one is not, or where the instruction would disturb the test (sleep, MSR).  None is a refusal to judge.
"""
VALID, UNDEFINED, NO_COPROCESSOR = 'valid', 'undefined', 'no coprocessor'


def classify16(op):
    top = op >> 8
    if op >> 12 == 11:                              # miscellaneous 16-bit instructions
                                                    # 기타 16비트 명령
        kind = op >> 5 & 0x7F
        if kind == 0b0110011:
            return None                             # CPS changes the masks
                                                    # CPS가 마스크를 바꾼다.
        # SP plus or minus, CB(N)Z in four places, extensions, PUSH, REV and REV16, REVSH, POP, BKPT, hints
        # SP 덧셈과 뺄셈, 네 위치의 CB(N)Z, 확장, PUSH, REV와 REV16, REVSH, POP, BKPT, 힌트
        if not (kind >> 3 in (0, 1, 3, 9, 11, 14, 15) or kind >> 2 == 0b00100 or kind >> 2 == 0b00101 or
                kind >> 4 in (0b010, 0b110) or kind >> 2 == 0b10100 or kind >> 1 == 0b101011):
            return UNDEFINED
        if top in (0xB4, 0xBC) and not op & 0xFF or top == 0xBE:
            return None                             # empty register lists; BKPT
                                                    # 빈 레지스터 목록과 BKPT
        if top == 0xBF:                             # hints and IT: WFE, WFI sleep; no judgement on IT AL with an E
                                                    # 힌트와 IT를 다룬다. WFE와 WFI는 잠든다. E가 있는 IT AL은 판정하지 않는다.
            return None if op & 0xF or op in (0xBF20, 0xBF30) else VALID
        return VALID
    if top == 0xDE:
        return UNDEFINED
    if top == 0xDF:
        return None                                 # SVC
                                                    # SVC 명령
    if op >> 12 == 12 and not op & 0xFF:
        return None
    if op >> 8 == 0x47:                             # BX, BLX
                                                    # BX, BLX 명령
        return VALID if not op & 7 and op >> 3 & 15 not in (13, 15) else None
    if op >> 8 in (0x44, 0x45, 0x46):
        low = not op & 0xC0
        return None if op >> 8 == 0x45 and low or 15 in (op >> 3 & 15, op >> 4 & 8 | op & 7) else VALID
    return VALID


def registers(*numbers):
    """An operand field that names SP or PC: not judged here, the case table has the legal ones."""
    return None if any(n in (13, 15) for n in numbers) else VALID


def data_processing(op, sets, n, d, others):
    if op not in (0, 1, 2, 3, 4, 8, 10, 11, 13, 14):
        return UNDEFINED
    used = [d, n]
    if op in (2, 3) and n == 15:
        used = [d]
    if op in (0, 4, 8, 13) and d == 15 and sets:
        used = [n]
    return registers(*used, *others)


def single(size, load, signed, first, second):
    n, t = first & 15, second >> 12
    if size == 3 or signed and (not load or size == 2):
        return UNDEFINED
    if n == 15:
        return registers(t) if load else UNDEFINED
    if first >> 7 & 1:                              # 12-bit offset
                                                    # 12비트 오프셋
        return registers(t, n)
    if not second >> 11 & 1:
        return UNDEFINED if second >> 6 & 31 else registers(t, n, second & 15)
    before, up, back = second >> 10 & 1, second >> 9 & 1, second >> 8 & 1
    if not before and not back:
        return UNDEFINED
    return None if back and n == t else registers(t, n)


def classify32(first, second):
    group, op = first >> 11 & 3, first >> 4 & 0x7F
    n, high, d, m = first & 15, second >> 12, second >> 8 & 15, second & 15
    if group != 2 and op & 0x40:                    # coprocessors
                                                    # 보조 프로세서
        return None if op & 0x30 == 0x30 or op & 0x3E == 0 else NO_COPROCESSOR
    if group == 1:
        if op & 0x20:
            return data_processing(op >> 1 & 15, op & 1, n, d, (m,)) if not second >> 15 else \
                UNDEFINED if op >> 1 & 15 not in (0, 1, 2, 3, 4, 8, 10, 11, 13, 14) else None
        if not op & 4:
            if op >> 3 & 3 in (0, 3):
                return UNDEFINED
            load, back = op & 1, op >> 1 & 1
            if second & 0x2000 or bin(second).count('1') < 2 or n == 15 or back and second >> n & 1 or \
               second >> 15 and (not load or second >> 14 & 1):
                return None
            return VALID
        index, kind = op >> 3 & 3, op & 3
        if index == 0 and kind == 0:                # STREX: status, value and address
                                                    # STREX의 상태, 값, 주소
            return None if d in (n, high) else registers(n, high, d)
        if index == 0 and kind == 1:
            return registers(n, high) if d == 15 else None
        if index == 1 and kind < 2:
            which = second >> 4 & 15
            if kind == 1 and which < 2:             # TBB, TBH
                                                    # TBB, TBH 명령
                return registers(m) if second >> 8 == 0xF0 and n != 13 else None
            if which not in (4, 5):
                return UNDEFINED
            if d != 15:
                return None
            return registers(n, high) if kind == 1 and m == 15 else \
                registers(n, high, m) if kind == 0 and m not in (n, high) else None
        back = op >> 1 & 1
        return None if n == 15 or back and n in (high, d) or high == d else registers(high, d)
    if group == 2:
        if second >> 15:
            branch = second >> 12 & 5
            if branch in (1, 5):
                return VALID
            if branch == 4:
                return UNDEFINED
            if op & 0x38 != 0x38:
                return VALID
            if op == 0x3A:
                return UNDEFINED if second >> 8 & 7 else None if second & 0x2800 or n != 15 or second & 0xFF in (2, 3) else VALID
            if op == 0x3B:
                which = second >> 4 & 15
                return UNDEFINED if which not in (2, 4, 5, 6) else VALID if (n, d) == (15, 15) and not second & 0x2000 and \
                    (which != 2 or m == 15) else None
            return None if op in (0x38, 0x39, 0x3E, 0x3F) else UNDEFINED
        if not op & 0x20:
            constant = (first >> 10 & 1) << 3 | high
            return UNDEFINED if op >> 1 & 15 not in (0, 1, 2, 3, 4, 8, 10, 11, 13, 14) else \
                None if constant in (1, 2, 3) and not second & 0xFF else data_processing(op >> 1 & 15, op & 1, n, d, ())
        which, low, last = op & 31, high << 2 | second >> 6 & 3, second & 31
        if which in (0, 10):
            return None if n == 13 else registers(d)
        if which in (4, 12):
            return registers(d)
        if which in (16, 18, 24, 26, 20, 22, 28):
            if second & 0x20 or first & 0x400:
                return None
            if which in (18, 26) and not low:       # SSAT16 and USAT16
                                                    # SSAT16과 USAT16 명령
                return UNDEFINED
            if which in (20, 28) and low + last > 31 or which == 22 and last < low:
                return None
            return registers(d) if which == 22 and n == 15 else registers(d, n)
        return UNDEFINED
    # group 3
    # 그룹 3
    if op & 0x60 == 0:
        if not op & 1:
            return UNDEFINED if op & 0x10 else single(op >> 1 & 3, 0, 0, first, second)
        return single(op >> 1 & 3, 1, op >> 4 & 1, first, second)
    which = second >> 4 & 15
    if op & 0x70 == 0x20:
        kind = op & 15
        if high != 15:
            return UNDEFINED
        if kind < 8 and which == 0:
            return registers(n, d, m)
        if kind in (0, 1, 4, 5) and which >= 8:
            return UNDEFINED if n != 15 else None if which & 4 else registers(d, m)
        if kind == 9 and which >> 2 == 2:
            return registers(d, m) if n == m else None
        if kind == 11 and which == 8:
            return registers(d, m) if n == m else None
        return UNDEFINED
    kind = op & 7
    if op & 8 == 0:
        return registers(n, m, d) if kind == 0 and (which == 0 or which == 1 and high != 15) and high != 13 else \
            None if kind == 0 and which < 2 else UNDEFINED
    if (kind, which) in ((1, 15), (3, 15)):
        return registers(n, d, m) if high == 15 else None
    if which == 0 and kind in (0, 2, 4, 6):
        return registers(n, high, d, m) if high != d else None
    return UNDEFINED

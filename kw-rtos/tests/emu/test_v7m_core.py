"""The Cortex-M3 core of the simulator (scripts/kwemu/cpu7.py, thumb2.py, monitor.py).

Decoder     all 16-bit encodings and a sample of the 32-bit ones for every first halfword against arm-none-eabi-objdump, which
            knows more architectures; rules written from the manual say what ARMv7-M leaves out and what it refuses.
Semantics   data processing against AddWithCarry() and Shift_C() written out here; directed cases for the rest; the programs of
            ctests/ and random C functions, built for the Cortex-M3, against the same source on the host.
Core        exceptions, faults, priorities, MPU, exclusive accesses, system registers, cycles: directed cases, and a program
            that is interrupted after every few instructions.

    python3 tests/emu/run_all.py -k test_v7m_core          all of it, as a part of the suite
    python3 tests/emu/test_v7m_core.py STUB ELF...          run firmware images of a kwref_arm board with a Cortex-M3
"""
import glob
import os
import random
import re
import struct
import sys

import fuzzgen
import harness
from harness import RAM_BASE as RAM
from kwemu import EmuError, Machine

M = 0xFFFFFFFF
CPU = ['-mcpu=cortex-m3', '-mthumb']
UNMAPPED = 0x30000000                             # normal memory of the default map, but nothing is there
                                                  # 기본 맵의 일반 메모리지만 그 위치에 아무것도 없다.


def machine(ncores=1, **options):
    m = Machine(ncores, cpu='cortex-m3', **options)
    m.map_rom(0, 0x40000)
    m.map_ram(RAM, 0x40000)
    return m


def assemble(out, name, source):
    base = os.path.join(out, name)
    harness.write_if_changed(base + '.S', ".syntax unified\n.thumb\n.text\n" + source)
    harness.tool(harness.ARM_AS, *CPU, '-o', base + '.o', base + '.S')
    harness.tool(harness.ARM_LD, '-Ttext=0', '-e', '0', '-o', base + '.elf', base + '.o')
    return base + '.elf'


# ---- decoder ------------------------------------------------------------------------------------------------------
# ---- 디코더

SPELLING = ((r'@ (0x[0-9a-f]+|<unpredictable>)$', ''), (r'@ 0x[0-9a-f]+$', ''), (r'0x([0-9a-f]+)', lambda x: str(int(x[1], 16))),
            (r'[#;@]', ' '), (r'\s+', ' '), (r'^ | $', ''), (r'\bsl\b', 'r10'), (r'\bfp\b', 'r11'), (r'\bip\b', 'r12'),
            (r'^(\w+)\.[wn]\b', r'\1'), (r'^negs (.*)$', r'rsbs \1, 0'), (r'^add r\d, pc, \d+ \((adr .*)\)$', r'\1'),
            (r', -?0\]', ']'), (r'^stmdb sp!, ', 'push '), (r'^ldmia sp!, ', 'pop '), (r'^nop \(mov r8, r8\)', 'mov r8, r8'),
            (r'^sevl$', 'nop {5}'), (r'^(p?ssbb|dfb)$', lambda x: 'dsb ' + {'ssbb': '0', 'pssbb': '4', 'dfb': '12'}[x[1]]),
            (r'^mov(s?) (\w+), (\w+), (lsl|lsr|asr|ror) (\d+)$', r'\4\1 \2, \3, \5'), (r'^mov(s?) (\w+), (\w+), rrx$', r'rrx\1 \2, \3'),
            (r'^(adc|and|asr|bic|eor|lsl|lsr|mul|orr|ror|sbc)s (r\d), (r\d)$', r'\1s \2, \2, \3'),
            (r'^(add|sub)(s? )(\w+), ([^,]*)$', r'\1\2\3, \3, \4'), (r'^muls (r\d), \1, (r\d)$', r'muls \1, \2, \1'),
            (r'^(ldrs?[bh]?)t (.*\[pc)', r'\1 \2'), (r'^ldrsh pc, |^pldw |^unallocated_hint ', 'hint '),
            (r'^(ld\w+|pl[di]|hint) (.*\[pc.*\]) \(?\d*( \d+|\))?$', r'\1 \2'), (r'^([ls][dt]rd .*\[\w+\])!$', r'\1'), (r'\], -0$', '], 0'),
            (r'\b(un)?sy$|\bcpsr_f\b', lambda x: 'apsr' if x[0] == 'cpsr_f' else ''), (r'\bcpsr\b', 'apsr'), (r'\bpsr\b', 'xpsr'),
            (r'\bapsr_nzcvq\b', 'apsr'), (r'^dbg (\d+)$', r'dbg \1'), (r' $', ''))
BARRIERS = {'oshld': 1, 'oshst': 2, 'osh': 3, 'nshld': 5, 'unst': 6, 'un': 7, 'ishld': 9, 'ishst': 10, 'ish': 11, 'ld': 13, 'st': 14}
# What the 32-bit encodings of ARMv7-M are called.
# ARMv7-M의 32비트 인코딩 이름이다.
KNOWN = re.compile(r'(adc|add|and|asr|bic|eor|lsl|lsr|mov|mvn|orn|orr|ror|rrx|rsb|sbc|sub)s?$|(addw|subw|adr|movw|movt|tst|teq|cmp|cmn'
                   r'|[su]bfx|bfi|bfc|[su]sat|clz|rbit|rev|rev16|revsh|[su]xt[bh]|mul|mla|mls|[su]mull|[su]mlal|[su]div|ldrs?[bh]?t?'
                   r'|str[bh]?t?|ldrd|strd|ldrex[bh]?|strex[bh]?|clrex|tb[bh]|ldmia|ldmdb|stmia|stmdb|push|pop|b|bl|b(eq|ne|cs|cc|mi'
                   r'|pl|vs|vc|hi|ls|ge|lt|gt|le)|msr|mrs|dsb|dmb|isb|nop|yield|wf[ei]|sev|dbg|udf|pld|pli|hint|csdb|esb)$')


def normalised(text):
    text = 'undefined' if re.search(r'(?i)<undefined>|undefined \(', text) else text.lower()
    for pattern, replacement in SPELLING:
        text = re.sub(pattern, replacement, text)
    word = text.split(' ')
    if word[0] in ('dsb', 'dmb', 'isb') and len(word) == 2 and word[1] in BARRIERS:
        text = f"{word[0]} {BARRIERS[word[1]]}"
    return text


def objdump(out, codes, size):
    path = os.path.join(out, 'decode.bin')
    with open(path, 'wb') as file:
        file.write(b''.join(struct.pack('<H', c) if size == 2 else struct.pack('<HH', c >> 16, c & 0xFFFF) for c in codes))
    listing = harness.tool('arm-none-eabi-objdump', '-D', '-z', '-b', 'binary', '-m', 'armv7e-m', '-M', 'force-thumb', path)
    lines = re.findall(r'^\s*([0-9a-f]+):\t[^\t]*\t(.*)$', listing.stdout.decode(), re.M)
    return [normalised(text) for addr, text in lines if int(addr, 16) % size == 0]


def decoded(cpu, code, addr, size):
    halfwords = {addr: code} if size == 2 else {addr: code >> 16, addr + 2: code & 0xFFFF}
    cpu._decode.fetch = halfwords.__getitem__
    try:
        op = cpu._decode(addr)
    except EmuError as error:
        return 'undefined' if 'undefined instruction' in error.reason else 'refused' if 'UNPREDICTABLE' in error.reason else error.reason
    if op.size != size:
        return f"a length of {op.size}"
    return 'coprocessor' if op.text.endswith('coprocessor') else normalised(op.text)


def refused16(code):
    """16-bit encodings that the manual calls UNPREDICTABLE, outside of an IT block."""
    return (code & 0xFFC0 == 0x4500 or code >> 8 == 0x45 and (code & 0x87 == 0x87 or code & 0x78 == 0x78) or        # CMP
        # CMP 명령
            code >> 8 == 0x47 and code & 7 != 0 or code in (0x47F8, 0x44FF) or                                      # BX, BLX PC, ADD PC, PC
                # BX, BLX PC, ADD PC, PC 명령
            code in (0xB400, 0xBC00) or code & 0xF0FF == 0xC000 or                                                  # empty lists
                # 빈 목록
            code & 0xFFE0 == 0xB660 and (code & 0xC or not code & 3))                                               # CPS
                # CPS 명령


def outside(code, text):
    """32-bit encodings that objdump names, but ARMv7-M leaves UNDEFINED, although the name exists there."""
    first, second = code >> 16, code & 0xFFFF
    if first >> 9 == 0x7C:                        # loads and stores with bits 11:6 or P, W that no form has
                                                  # 비트 11:6이나 P, W가 어떤 형식에도 맞지 않는 읽기 및 저장 명령
        return first & 0x80 == 0 and first & 15 != 15 and (second & 0xFC0 != 0 and second & 0x800 == 0 or second & 0xD00 == 0x800) \
            or first & 0x11F == 0x00F or first & 0x60 == 0x60 or first & 0x150 == 0x140 or first & 0x110 == 0x100
    return (text.startswith('subs pc, lr') or first >> 11 == 30 and second >> 14 == 3 and not second >> 12 & 1 or   # ERET, BLX
        # ERET, BLX 명령
            text in ('esb', 'csdb'))


def takes_sp_or_pc(text):
    """True if an instruction with SP or PC among its operands is one that may have them (A5.1.2, A5.1.3)."""
    name, _, operands = text.partition(' ')
    plain = re.sub(r'\[(sp|pc)', '[', operands)   # the base of a memory access; checked with the rest below
                                                  # 메모리 접근의 기준 주소다. 아래에서 나머지와 함께 검사한다.
    if name in ('b', 'bl') or not re.search(r'\b(sp|pc)\b', operands):
        return True
    if name.startswith(('str', 'stm')) and '[pc' in operands or name.startswith(('ldrex', 'tb')) and ('[pc' if name[0] == 'l' else '[sp') in operands:
        return False
    if not re.search(r'\b(sp|pc)\b', plain):
        return not (name in ('ldrd', 'strd') and '[pc' in operands and ('!' in operands or '],' in operands))
    if name == 'ldr':
        return re.match(r'(sp|pc), [^,]*(, #?-?[^sp]\w*(, lsl \d)?)?\]?', plain) is not None and not re.search(r', (sp|pc)\b', plain[2:])
    if name == 'str':
        return re.match(r'sp, ', plain) is not None and not re.search(r', (sp|pc)\b', plain[2:])
    if name in ('pop', 'push') or name[:3] in ('ldm', 'stm'):
        registers = operands[operands.find('{'):]
        return 'sp' not in registers and ('pc' not in registers or name in ('pop', 'ldmia', 'ldmdb') and 'lr' not in registers) \
            and not operands.startswith('pc')
    if name == 'mov':
        return re.match(r'(sp, (r\d+|lr)|(r\d+|lr), sp)$', operands) is not None
    if name in ('add', 'adds', 'addw', 'sub', 'subs', 'subw'):          # SP may be the first operand, and then the result
        # SP를 첫 피연산자로 쓸 수 있고 이때 결과도 SP에 둘 수 있다.
        match = re.match(r'(\w+), sp, (\w+)(, (\w+)( \d+)?)?$', operands)
        return match is not None and match[1] != 'pc' and match[2] not in ('sp', 'pc') and \
            (match[1] != 'sp' or match[3] is None or match[4] == 'lsl' and int(match[5]) <= 3)
    return name in ('cmp', 'cmn') and re.match(r'sp, (?!sp|pc)', operands) is not None


def refusal(code, text):
    """True if the manual calls a 32-bit encoding with ordinary registers UNPREDICTABLE."""
    first, second = code >> 16, code & 0xFFFF
    name, _, operands = text.partition(' ')
    registers = re.findall(r'\br\d+\b|\bsp\b|\blr\b|\bpc\b', operands)
    base = re.search(r'\[(\w+)', operands)
    if name.startswith(('ldm', 'stm', 'push', 'pop')):                           # one register, or the base in the list and updated
        # 레지스터 하나이거나 기준 레지스터가 목록에 있으면서 갱신되는 경우
        return (second & 0xDFFF).bit_count() < 2 or second & 0x2000 != 0 or '!' in operands and second >> (first & 15) & 1 == 1
    if name in ('tt', 'tta', 'ttt', 'ttat', 'clrm'):                            # of ARMv8-M: STREX with PC, LDM with PC as the base
        # ARMv8-M의 명령이다. PC를 쓰는 STREX와 PC를 기준으로 쓰는 LDM이다.
        return True
    if name.startswith('strex'):
        return registers[0] in registers[1:] or name != 'strex' and second >> 8 & 15 != 15
    if name in ('msr', 'mrs'):
        return (second & 0xFF not in (0, 1, 2, 3, 5, 6, 7, 8, 9, 16, 17, 18, 19, 20) or
                (first & 0x10 != 0 or second & 0x2F00 != 0x0800 if name == 'msr' else first != 0xF3EF or second & 0x2000 != 0))
    if first >> 9 == 0x74 and first & 0x20 and base and base[1] in ('pc', *registers[:2]):
        return True
    if first >> 9 == 0x7C and base and ('!' in operands or '],' in operands) and base[1] == registers[0]:
        return True
    return (name == 'ldrd' and registers[0] == registers[1] or name in ('umull', 'smull', 'umlal', 'smlal') and registers[0] == registers[1] or
            first >> 4 in (0xFA9, 0xFAB) and first & 15 != second & 15 or
            name in ('bfi', 'bfc') and second & 31 < (second >> 10 & 28 | second >> 6 & 3) or
            name in ('sbfx', 'ubfx') and (second & 31) + (second >> 10 & 28 | second >> 6 & 3) > 31 or
            first >> 11 == 30 and second & 0x80FF == 0 and second >> 12 & 7 in (1, 2, 3) and first & 0x600 == 0 or       # 0x00000000 repeated
                # 0x00000000 반복
            name in ('pld', 'pli', 'hint') and first & 0x80 == 0 and first & 15 != 15 and second >> 8 & 15 not in (0, 12) or
            name == 'hint' and first & 0x10F == 0x00F or should_be(code))                       # table A5-19: LDRH (literal), Rt = 15
                # 표 A5-19의 LDRH(리터럴)에서 Rt = 15인 경우


def should_be(code):
    """True if a bit has not the value that is written as (0) or (1) in the encoding diagram."""
    return any(code & mask == value and code & ones != ones or code & mask == value and code & zeros for mask, value, ones, zeros in (
        (0xFF808000, 0xEA000000, 0, 0), (0xFE008000, 0xEA008000, 0, 0x8000), (0xFB008000, 0xF3000000, 0, 0x04000020),
        (0xFFF000F0, 0xE8D00000, 0xF000, 0x0F00), (0xFFF000E0, 0xE8D00040, 0x0F0F, 0), (0xFFF00000, 0xE8500000, 0x0F00, 0),
        (0xFFF000E0, 0xE8C00040, 0x0F00, 0), (0xFF80F0C0, 0xFA00F080, 0, 0x40), (0xFFD0F0F0, 0xFB90F0F0, 0xF000, 0),
        (0xFFD000F0, 0xFB9000F0, 0xF000, 0), (0xFFFFD000, 0xF3BF8000, 0x0F00, 0x2000), (0xFFF0D000, 0xF3B08000, 0xF0F00, 0x2000),
        (0xFFF0D700, 0xF3A08000, 0xF0000, 0x2800)))


def test_decoder_16(group, out):
    codes = [0xBF00 if code >> 8 == 0xBF and code & 15 else code for code in range(0xE800)]                         # IT: see test_it()
        # IT는 test_it()을 본다.
    want, cpu = objdump(out, codes, 2), machine().cores[0]
    for top in range(0xE8):
        wrong = []
        for code in codes[top << 8:top + 1 << 8]:
            addr = 2 * code if code >> 8 != 0xBF else 2 * codes.index(code)
            expected = ('refused' if refused16(code) else 'undefined' if want[addr // 2].split(' ')[0] in ('hlt', 'setend', 'setpan')
                        else want[addr // 2])
            got = decoded(cpu, code, addr, 2)
            if got != expected:
                wrong.append(f"{code:04x}: '{got}', expected '{expected}'")
        group.check(not wrong, f"encodings {top:02x}xx: {len(wrong)} differ, first {wrong[:3]}")


def sample32(count, seed=5):
    """`count` second halfwords for every first halfword, half of them with the patterns that select an instruction."""
    rng = random.Random(seed)
    shapes = (lambda x: x, lambda x: x & 0x8FFF, lambda x: x | 0xF000, lambda x: x & 0x0FFF, lambda x: x & 0xF0FF, lambda x: x & 0xFF0F | 0xF080,
              lambda x: x & 0x0F0F | 0xF000, lambda x: x & 0x7FFF, lambda x: x & 0xFF | 0x8F00, lambda x: x & 0xF03F)
    return [first << 16 | rng.choice(shapes)(rng.getrandbits(16)) for first in range(0xE800, 0x10000) for _ in range(count)]


def test_decoder_32(group, out, count):
    codes = sample32(count)
    codes += [0xF3BF8F00 | kind << 4 | option for kind in (2, 4, 5, 6) for option in range(16)]
    codes += [0xF3AF8000 | hint for hint in range(256)]
    codes += [0xF3EF8000 | d << 8 | sysm for d in range(16) for sysm in range(24)]
    codes += [0xF3808800 | n << 16 | sysm for n in range(16) for sysm in range(24)]
    codes += [0xE8500F00 | n << 16 | t << 12 | 0x21 for n in range(16) for t in range(16)]
    codes += [0xE8C00F40 | load << 20 | n << 16 | t << 12 | half << 4 | (15 if load else 7)
              for load in (0, 1) for n in range(16) for t in range(16) for half in (0, 1)]
    want, cpu = objdump(out, codes, 4), machine().cores[0]
    bad, count_of = {}, {}
    for index, (code, theirs) in enumerate(zip(codes, want)):
        got, coprocessor = decoded(cpu, code, 4 * index, 4), code >> 26 & 0x3B == 0x3B
        name, kind = theirs.split(' ')[0], got if got in ('undefined', 'refused', 'coprocessor') else 'decoded'
        count_of[kind] = count_of.get(kind, 0) + 1
        if coprocessor:                           # op1 = 00000x and 11xxxx are UNDEFINED (A5.3.18)
                                                  # op1이 00000x나 11xxxx이면 UNDEFINED다(A5.3.18).
            right = kind == ('undefined' if code >> 21 & 0x1F == 0 or code >> 24 & 3 == 3 else 'coprocessor')
        elif kind == 'decoded':
            if match := re.match(r'(add|sub)w (\w+), pc, (\d+)$', theirs):         # ADR
                # ADR 명령
                offset = int(match[3]) * (1 if match[1] == 'add' else -1)
                name, theirs = 'adr', f"adr {match[2]}, {4 * index + 4 + offset & M}"
            if code >> 8 == 0xF3AF80 and got == f"nop {{{code & 0xFF}}}":        # hints that later architectures use
                # 이후 아키텍처가 사용하는 힌트
                name = theirs = got
            right = got == theirs and not refusal(code, theirs) and (KNOWN.match(name) or got.startswith('nop')) and takes_sp_or_pc(theirs)
        elif kind == 'undefined':
            right = not KNOWN.match(name) or outside(code, theirs)
        else:                                     # refused: SP or PC, a register twice, or something in refusal()
                                                  # SP 또는 PC, 같은 레지스터 두 번, 또는 refusal()에 해당하면 거부한다.
            right = theirs == 'undefined' or not takes_sp_or_pc(theirs) or refusal(code, theirs)
        if not right:
            bad.setdefault((code >> 20, kind, name), []).append(f"{code:08x}: '{got}', objdump '{theirs}'")
    for (_, kind, name), examples in bad.items():
        group.check(False, f"{kind} / {name}: {len(examples)} differ, first {examples[:2]}")
    group.check(not bad, f"{len(codes)} encodings")
    group.note(f"{len(codes)} 32-bit encodings: " + ', '.join(f"{n} {kind}" for kind, n in sorted(count_of.items())))
    # Nothing is refused that the manual allows: every instruction form with ordinary registers, from the assembler.
    # 매뉴얼이 허용한 명령이 거부되지 않는지 확인한다. 어셈블러에서 일반 레지스터로 모든 명령 형식을 만든다.
    forms = [line for line in ALLOWED.strip().split('\n')]
    elf = assemble(out, 'allowed', '\n'.join(forms) + '\n')
    m = machine()
    m.load_elf(elf)
    addr = 0
    for form in forms:
        try:
            op = m.cores[0]._decode(addr)
            group.check(op.size in (2, 4), form)
            addr += op.size
        except EmuError as error:
            group.check(False, f"{form}: {error.reason}")
            addr += 4


# Forms at the edge of what is allowed; all of them are legal.
# 허용 범위의 경계에 있지만 모두 유효한 형식이다.
ALLOWED = """
    mov.w sp, r1
    mov.w r1, sp
    add.w sp, sp, #8
    add.w sp, sp, r1, lsl #3
    sub.w sp, sp, r1
    adds.w r1, sp, r2, asr #5
    subs.w r1, sp, #0x100
    addw r1, sp, #4095
    subw sp, sp, #4
    cmp.w sp, r1, lsl #7
    cmn.w sp, #1
    ldr.w sp, [r1, #4]
    ldr.w sp, [r1], #4
    ldr.w pc, [sp, #4]
    ldr.w pc, [r1, r2, lsl #2]
    str.w sp, [r1, #-4]!
    str.w r1, [sp, #-4]!
    ldmia.w r1!, {r2, r3, pc}
    ldmdb r1, {r1, lr}
    stmdb sp!, {r4, lr}
    pop.w {r4, r11, pc}
    pld [r1, #4]
    pld [r1, r2, lsl #1]
    pli [r1, #-4]
    strd r1, r1, [sp, #-8]!
    ldrd r1, r2, [r1]
    strex r1, r2, [sp, #1020]
    mla r1, r2, r3, lr
    umlal r1, r2, r1, r2
    bfi r1, r1, #0, #32
    sbfx r1, r2, #31, #1
    ssat r1, #32, r2, asr #31
    usat r1, #0, r2, lsl #31
    movs.w r1, r2, rrx
    tbb [pc, r1]
"""


# ---- data processing against the definitions of the manual ----------------------------------------------------------
# ---- 데이터 처리를 매뉴얼 정의와 비교

def add_with_carry(x, y, carry):
    total = x + y + carry
    signed_total = sum(v - (v >> 31 << 32) for v in (x, y)) + carry
    result = total & M
    return result, int(total != result), int(signed_total != result - (result >> 31 << 32))


def shift_c(value, kind, amount, carry):
    """One bit at a time, to be plainly right."""
    if kind == 'rrx':
        return carry << 31 | value >> 1, value & 1
    for _ in range(amount):
        if kind == 'lsl':
            value, carry = value << 1 & M, value >> 31
        elif kind == 'lsr':
            value, carry = value >> 1, value & 1
        elif kind == 'asr':
            value, carry = value >> 1 | value & 0x80000000, value & 1
        else:
            value, carry = value >> 1 | (value & 1) << 31, value & 1
    return value, carry


OPERATIONS = {
    'and': lambda x, y, c, k: (x & y, k, None), 'bic': lambda x, y, c, k: (x & (M - y), k, None),
    'orr': lambda x, y, c, k: (x | y, k, None), 'orn': lambda x, y, c, k: (x | M - y, k, None),
    'eor': lambda x, y, c, k: (x ^ y, k, None), 'mov': lambda x, y, c, k: (y, k, None), 'mvn': lambda x, y, c, k: (M - y, k, None),
    'add': lambda x, y, c, k: add_with_carry(x, y, 0), 'adc': lambda x, y, c, k: add_with_carry(x, y, c),
    'sub': lambda x, y, c, k: add_with_carry(x, M - y, 1), 'sbc': lambda x, y, c, k: add_with_carry(x, M - y, c),
    'rsb': lambda x, y, c, k: add_with_carry(M - x, y, 1)}
TESTS = {'tst': 'and', 'teq': 'eor', 'cmp': 'sub', 'cmn': 'add'}
VALUES = (0, 1, 2, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFFFF, 0xFFFF, 0x12345678, 0xAAAAAAAA)


def test_data_processing(group, out):
    """Every operation with every kind of second operand, with and without flags, outside of an IT block and inside."""
    rng, cases, source = random.Random(3), [], []
    second = [('', '', 0), *((f", {kind} #{n}", kind, n) for kind, n in (('lsl', 1), ('lsl', 31), ('lsr', 1), ('lsr', 32), ('asr', 1),
                                                                         ('asr', 32), ('ror', 1), ('ror', 31))), (', rrx', 'rrx', 1)]
    constants = (0, 0xFF, 0x00AB00AB, 0xAB00AB00, 0xABABABAB, 0xFF000000, 0x80000000, 0x000003FC, 0x1FE00000)

    def add(op, S, text, kind, amount, constant=None):
        name = op if op in TESTS else op + ('s' if S else '')
        first = '' if op in ('mov', 'mvn') else 'r1, '
        if op == 'mov' and amount and kind != 'rrx':                              # the assembler wants its own name for it
            # 어셈블러는 자체 이름을 요구한다.
            name, text = kind + name[3:], f"r2, #{amount}"
        label = f"c{len(cases)}"
        cases.append((label, op, S or op in TESTS, kind, amount, constant, text))
        source.append(f".thumb_func\n{label}: {name}.w {'' if op in TESTS else 'r0, '}{first}{text}\n bx lr")

    for op in (*OPERATIONS, *TESTS):
        for S in ((1,) if op in TESTS else (0, 1)):
            for suffix, kind, amount in second:
                add(op, S, 'r2' + suffix, kind, amount)
            for constant in constants:
                add(op, S, f"#{constant:#x}", 'const', 0, constant)
    m = machine()
    elf = m.load_elf(assemble(out, 'alu', '\n'.join(source) + '\n'))
    cpu = m.cores[0]
    cpu.sp = RAM + 0x1000
    for label, op, S, kind, amount, constant, text in cases:
        wrong = []
        for _ in range(12):
            x, y = (rng.choice(VALUES) if rng.random() < 0.5 else rng.getrandbits(32) for _ in range(2))
            before = [rng.getrandbits(1) for _ in range(4)]
            cpu.flags[:4] = before
            cpu.call(elf.symbol(label), 0x5A5A5A5A, x, y)
            if kind == 'const':
                value, carry = constant, constant >> 31 if constant > 0xFF and constant not in constants[2:5] else before[2]
            else:
                value, carry = shift_c(y, kind, amount, before[2])
            result, c, v = OPERATIONS[TESTS.get(op, op)](x, value, before[2], carry)
            flags = [result >> 31, int(result == 0), c, before[3] if v is None else v] if S else before
            want = (0x5A5A5A5A if op in TESTS else result, flags)
            got = (cpu.regs[0], [int(f) for f in cpu.flags[:4]])
            if got != want:
                wrong.append(f"r1={x:#x} r2={y:#x} nzcv={before}: {got}, expected {want}")
        group.check(not wrong, f"{op}{'s' if S else ''} {text}: {wrong[:2]}")


# ---- directed cases ---------------------------------------------------------------------------------------------------
# ---- 조건을 직접 지정한 사례

DATA = RAM + 0x100                                # r1 of the cases; the bytes there are 80 81 82 ...
                                                  # 사례에서 r1이 가리키는 바이트는 80 81 82 ... 순이다.
# (instructions, registers before, registers after); q: the Q flag, flags: NZCV as text after the case.
# (명령, 실행 전 레지스터, 실행 후 레지스터) 순이다. q는 Q 플래그이고 flags는 실행 후 NZCV를 텍스트로 나타낸 값이다.
CASES = [
    ("movw r0, #0xBEEF; movt r0, #0xDEAD", {}, {0: 0xDEADBEEF}),
    ("bfi r0, r1, #8, #4", {0: M, 1: 0x12345675}, {0: 0xFFFFF5FF}),
    ("bfc r0, #4, #24", {0: M}, {0: 0xF000000F}),
    ("bfi r0, r1, #0, #32", {0: 1, 1: 0x89ABCDEF}, {0: 0x89ABCDEF}),
    ("ubfx r0, r1, #4, #8", {1: 0x12345678}, {0: 0x67}),
    ("sbfx r0, r1, #4, #4", {1: 0x000000F0}, {0: M}),
    ("sbfx r0, r1, #0, #32", {1: 0x80000001}, {0: 0x80000001}),
    ("clz r0, r1; rbit r2, r1", {1: 0x00010000}, {0: 15, 2: 0x8000}),
    ("clz r0, r1", {1: 0}, {0: 32}),
    ("rev.w r0, r8; rev16.w r2, r8; revsh.w r3, r8", {8: 0x112233F4}, {0: 0xF4332211, 2: 0x2211F433, 3: 0xFFFFF433}),
    ("sxtb.w r0, r1, ror #8; uxth.w r2, r1, ror #24; sxth r3, r1", {1: 0x80FF8001}, {0: 0xFFFFFF80, 2: 0x0180, 3: 0xFFFF8001}),
    ("ssat r0, #8, r1", {1: 200}, {0: 127, 'q': 1}),
    ("ssat r0, #8, r1", {1: M - 199}, {0: M - 127, 'q': 1}),
    ("ssat r0, #8, r1, asr #1", {1: 200}, {0: 100, 'q': 0}),
    ("usat r0, #8, r1, lsl #4", {1: 0xFFFFFFF0}, {0: 0, 'q': 1}),
    ("usat r0, #8, r1", {1: 255}, {0: 255, 'q': 0}),
    ("lsls r0, r1, r2", {1: 1, 2: 32}, {0: 0, 'flags': 'nZCv'}),
    ("lsrs.w r0, r1, r2", {1: 0x80000000, 2: 33}, {0: 0, 'flags': 'nZcv'}),
    ("asrs.w r0, r1, r2", {1: 0x80000000, 2: 200}, {0: M, 'flags': 'NzCv'}),
    ("rors.w r0, r1, r2", {1: 0x80000000, 2: 32}, {0: 0x80000000, 'flags': 'NzCv'}),
    ("movs r0, #0; lsls.w r0, r1, r2", {1: 5, 2: 0x100}, {0: 5, 'flags': 'nzcv'}),
    ("mul r0, r1, r2; mla r3, r1, r2, r4; mls r5, r1, r2, r4", {1: 0x10001, 2: 0x10001, 4: 5}, {0: 0x20001, 3: 0x20006, 5: 0xFFFE0004}),
    ("umull r0, r3, r1, r2", {1: M, 2: M}, {0: 1, 3: 0xFFFFFFFE}),
    ("smull r0, r3, r1, r2", {1: M, 2: 5}, {0: 0xFFFFFFFB, 3: M}),
    ("umlal r0, r3, r1, r2", {0: M, 3: 0, 1: M, 2: M}, {0: 0, 3: M}),
    ("smlal r0, r3, r1, r2", {0: 0, 3: 0, 1: 0x80000000, 2: 0x80000000}, {0: 0, 3: 0x40000000}),
    ("sdiv r0, r1, r2; udiv r3, r1, r2", {1: 0xFFFFFFF9, 2: 2}, {0: 0xFFFFFFFD, 3: 0x7FFFFFFC}),
    ("sdiv r0, r1, r2; sdiv r3, r2, r1", {1: 7, 2: 0xFFFFFFFE}, {0: 0xFFFFFFFD, 3: 0}),
    ("sdiv r0, r1, r2; udiv r3, r1, r2", {1: 0x80000000, 2: M}, {0: 0x80000000, 3: 0}),
    ("sdiv r0, r1, r2; udiv r3, r1, r2", {1: 9, 2: 0}, {0: 0, 3: 0}),
    # addressing
    # 주소 지정
    ("ldr.w r0, [r1, #4]; ldrh.w r2, [r1, #2]; ldrsb.w r3, [r1, #1]; ldrsh.w r4, [r1, #2]", {1: DATA},
     {0: 0x87868584, 2: 0x8382, 3: 0xFFFFFF81, 4: 0xFFFF8382}),
    ("ldr r0, [r1, #4]!; ldrb r2, [r1], #-1; ldrh r3, [r1, #-1]!", {1: DATA}, {0: 0x87868584, 2: 0x84, 3: 0x8382, 1: DATA + 2}),
    ("ldr.w r0, [r1, r2, lsl #2]; ldrsh.w r3, [r1, r2, lsl #1]", {1: DATA, 2: 3}, {0: 0x8F8E8D8C, 3: 0xFFFF8786}),
    ("ldr r0, [r1, #1]; ldrh r2, [r1, #3]; ldrsh r3, [r1, #5]", {1: DATA}, {0: 0x84838281, 2: 0x8483, 3: 0xFFFF8685}),        # unaligned
        # 비정렬 접근
    ("str r0, [r1, #0x21]; ldr r2, [r1, #0x20]; ldr r3, [r1, #0x24]", {0: 0x11223344, 1: DATA}, {2: 0x223344A0, 3: 0xA7A6A511}),
    ("str r0, [r1, #-4]!; strh r0, [r1], #2; strb r0, [r1, #0]; ldr r2, [r1, #-2]", {0: 0x11223344, 1: DATA + 0x44},
     {1: DATA + 0x42, 2: 0x11443344}),
    ("ldrd r0, r2, [r1, #8]!; strd r0, r2, [r1], #-8; ldr r3, [r1, #12]", {1: DATA}, {0: 0x8B8A8988, 2: 0x8F8E8D8C, 1: DATA, 3: 0x8F8E8D8C}),
    ("ldmia r1!, {r0, r2, r8}; ldmdb r1, {r3, r4}", {1: DATA}, {0: 0x83828180, 2: 0x87868584, 8: 0x8B8A8988, 1: DATA + 12,
                                                                 3: 0x87868584, 4: 0x8B8A8988}),
    ("stmdb r1!, {r0, r2, r8}; ldr r3, [r1, #8]", {0: 1, 2: 2, 8: 3, 1: DATA + 0x60}, {1: DATA + 0x54, 3: 3}),
    ("ldmia.w r1, {r0, r1}", {1: DATA}, {0: 0x83828180, 1: 0x87868584}),
    ("push.w {r4, r8}; mov r8, #0; pop.w {r3, r8}; add r0, sp, #0", {4: 77, 8: 88}, {3: 77, 8: 88}),
    ("ldrt r0, [r1, #4]; strbt r0, [r1, #8]; ldrsbt r2, [r1, #8]", {1: DATA}, {0: 0x87868584, 2: 0xFFFFFF84}),
    # branches
    # 분기 명령
    ("cbz r0, 1f; movs r2, #1; 1: cbnz r1, 2f; movs r3, #1; 2: nop", {0: 0, 1: 0, 2: 9, 3: 9}, {2: 9, 3: 1}),
    ("tbb [pc, r0]; 0: .byte (1f-0b)/2, (2f-0b)/2; 1: movs r2, #1; b 3f; 2: movs r2, #2; 3: nop", {0: 1}, {2: 2}),
    ("tbh [pc, r0, lsl #1]; 0: .short (1f-0b)/2, (2f-0b)/2; 1: movs r2, #1; b 3f; 2: movs r2, #2; 3: nop", {0: 0}, {2: 1}),
    ("cmp r0, r0; beq.w 1f; movs r2, #1; 1: bne.w 2f; movs r3, #1; 2: nop", {2: 9, 3: 9}, {2: 9, 3: 1}),
    ("mov r4, lr; bl 1f; b 2f; 1: movs r0, #3; bx lr; 2: mov lr, r4", {}, {0: 3}),
    ("mov r4, lr; adr.w r0, 1f; adds r0, #1; blx r0; b 2f; .balign 4; 1: movs r3, #5; bx lr; 2: mov lr, r4", {}, {3: 5}),
    # IT: flags are not set inside, except by comparisons; the condition is looked at again for every instruction
    # IT 블록 안에서는 비교 명령만 플래그를 설정한다. 명령마다 조건을 다시 판정한다.
    ("cmp r0, #1; ite eq; moveq r2, #10; movne r2, #20; ite ne; addne r3, r2, #1; addeq r3, r2, #2", {0: 1}, {2: 10, 3: 12, 'flags': 'nZCv'}),
    ("cmp r0, #1; itt eq; cmpeq r1, #5; moveq r2, #10", {0: 1, 1: 4, 2: 0}, {2: 0, 'flags': 'Nzcv'}),
    ("cmp r0, #1; it ne; movne r2, #1; adds r3, r0, #0", {0: 1, 2: 7}, {2: 7, 3: 1, 'flags': 'nzcv'}),
    ("movs r0, #0; itete mi; submi r2, #1; subpl r2, #2; submi r2, #4; subpl r2, #8", {2: 100}, {2: 90}),
    ("movs r0, #0; itt eq; addseq r2, r2, #1; bfieq r3, r0, #0, #8", {2: M, 3: M}, {2: 0, 3: 0xFFFFFF00, 'flags': 'nZCv'}),
    # special registers
    # 특수 레지스터
    ("msr apsr_nzcvq, r0; mrs r1, apsr; mrs r2, xpsr; mrs r3, ipsr", {0: M}, {1: 0xF8000000, 2: 0xF8000000, 3: 0}),
    ("msr basepri, r0; mrs r1, basepri; msr basepri_max, r2; mrs r3, basepri_max; msr basepri, r4", {0: 0x43, 2: 0x81, 4: 0},
     {1: 0x43, 3: 0x43}),
    ("msr basepri_max, r0; msr basepri_max, r2; mrs r1, basepri; msr basepri, r2", {0: 0x43, 2: 0}, {1: 0x43}),
    ("cpsid if; mrs r0, primask; mrs r1, faultmask; cpsie f; mrs r2, faultmask; cpsie i; mrs r3, primask", {}, {0: 1, 1: 1, 2: 0, 3: 0}),
    ("movs r0, #1; msr faultmask, r0; mrs r1, faultmask; movs r0, #0; msr faultmask, r0; mrs r2, faultmask", {}, {1: 1, 2: 0}),
    # exclusive accesses: one monitor without an address
    # 배타적 접근용으로 주소 없는 모니터 하나를 쓴다.
    ("ldrex r0, [r1]; strex r2, r3, [r1, #4]; strex r4, r3, [r1]", {1: DATA, 3: 5}, {0: 0x83828180, 2: 0, 4: 1}),
    ("ldrexb r0, [r1]; clrex; strexb r2, r3, [r1]; ldrexh r4, [r1]; strexh r5, r3, [r1]", {1: DATA, 3: 5}, {0: 0x80, 2: 1, 4: 0x8180, 5: 0}),
]


def test_cases(group, out):
    source = [f".thumb_func\n.balign 4\nc{i}: {text}\n bx lr\n.balign 4\n.ltorg" for i, (text, _, _) in enumerate(CASES)]
    m = machine()
    elf = m.load_elf(assemble(out, 'cases', '\n'.join(source) + '\n'))
    cpu = m.cores[0]
    for i, (text, before, after) in enumerate(CASES):
        m.write_bytes(DATA, bytes(range(0x80, 0x100)))
        cpu.reset()
        cpu.sp = RAM + 0x1000
        for r, value in before.items():
            cpu.regs[r] = value
        try:
            cpu.call(elf.symbol(f"c{i}"), *cpu.regs[:4], max_steps=1000)
        except EmuError as error:
            group.check(False, f"{text}: {error.reason}")
            continue
        flags = ''.join(c if on else c.lower() for c, on in zip('NZCV', cpu.flags))
        got = {r: {'q': cpu.flags[4], 'flags': flags}[r] if isinstance(r, str) else cpu.regs[r] for r in after}
        group.check(got == after, f"{text}: {got}, expected {after}")


def test_it(group, out):
    """All conditions in all shapes of an IT block, against the flags."""
    conditions = ('eq', 'ne', 'cs', 'cc', 'mi', 'pl', 'vs', 'vc', 'hi', 'ls', 'ge', 'lt', 'gt', 'le')
    holds = (lambda n, z, c, v: z, lambda n, z, c, v: not z, lambda n, z, c, v: c, lambda n, z, c, v: not c, lambda n, z, c, v: n,
             lambda n, z, c, v: not n, lambda n, z, c, v: v, lambda n, z, c, v: not v, lambda n, z, c, v: c and not z,
             lambda n, z, c, v: not c or z, lambda n, z, c, v: n == v, lambda n, z, c, v: n != v, lambda n, z, c, v: not z and n == v,
             lambda n, z, c, v: z or n != v)
    shapes = ('', 't', 'e', 'tt', 'te', 'et', 'ee', 'ttt', 'eet', 'tee', 'ete', 'eee')
    source = []
    for i, name in enumerate(conditions):
        for shape in shapes:
            body = '\n'.join(f" add{name if x == 't' else conditions[i ^ 1]}{'.w' if at & 1 else ''} r0, #{1 << at}"
                             for at, x in enumerate('t' + shape))
            source.append(f".thumb_func\n{name}_{shape or 'x'}: it{shape} {name}\n{body}\n add r0, #16\n bx lr")
    m = machine()
    elf, cpu = m.load_elf(assemble(out, 'it', '\n'.join(source) + '\n')), m.cores[0]
    cpu.sp = RAM + 0x1000
    for i, name in enumerate(conditions):
        wrong = []
        for shape in shapes:
            for flags in range(16):
                nzcv = [flags >> 3 & 1, flags >> 2 & 1, flags >> 1 & 1, flags & 1]
                cpu.flags[:4] = nzcv
                got = cpu.call(elf.symbol(f"{name}_{shape or 'x'}"), 0)
                want = 16 + sum(1 << at for at, x in enumerate('t' + shape) if bool(holds[i](*nzcv)) == (x == 't'))
                if got != want:
                    wrong.append((shape, nzcv, got, want))
        group.check(not wrong, f"it {name}: {wrong[:3]}")
    for text, why in (("it eq; cbz r0, .", "not permitted"), ("itt eq; beq.n .; nop", "a branch inside"), ("it eq; .short 0xBF08", "not permitted"),
                      ("itt eq; popeq {pc}; nop", "a branch inside"), ("it eq; .short 0xB672", "not permitted"),
                      (".short 0xBFFF", "a condition")):
        m = machine()
        base = os.path.join(out, 'refused')
        harness.write_if_changed(base + '.S', ".syntax unified\n.thumb\n" + text.replace('beq.n .', '.short 0xE7FE').replace(
            'cbz r0, .', '.short 0xB100').replace('popeq {pc}', '.short 0xBD00') + "\n")
        harness.tool(harness.ARM_AS, *CPU, '-mimplicit-it=always', '-o', base + '.o', base + '.S')
        harness.tool(harness.ARM_LD, '-Ttext=0', '-e', '0', '-o', base + '.elf', base + '.o')
        m.load_elf(base + '.elf')
        m.cores[0].sp = RAM + 0x1000
        m.cores[0].xpsr = 0x41000000
        group.raises(lambda: m.cores[0].call(0, max_steps=4), why, text)


# ---- exceptions -----------------------------------------------------------------------------------------------------
# ---- 예외

# LDM and STM that fail at a register, in and outside of an IT block.
# IT 블록 안팎에서 특정 레지스터에 이르러 실패하는 LDM과 STM이다.
PARTS = """
.thumb_func
stores:     stmia r1!, {r4-r7}
            b .
.thumb_func
wide:       stmdb r1!, {r4-r11}
            b .
.thumb_func
loads:      ldmia.w r1, {r0, r2, r9, pc}
            b .
.thumb_func
in_block:   it eq
            stmiaeq r1!, {r4-r7}
            b .
.thumb_func
pair:       strd r4, r5, [r1]
            b .
"""


def test_ici(group, out):
    """The option ici: the frame of an LDM or STM that faults names the register whose access failed, and the core does not
    return to it."""
    end = RAM + 0x40000
    for label, r1, number, bits in (('stores', end, 5, 4 << 12), ('stores', end - 8, 5, 6 << 12), ('wide', UNMAPPED + 0x100, 5, 4 << 12),
                                    ('wide', end + 0x20 - 4, 5, 5 << 12), ('loads', end - 8, 5, 9 << 12), ('loads', end - 12, 5, 15 << 12),
                                    ('loads', end, 5, 0), ('stores', RAM + 2, 6, 0), ('in_block', end - 8, 5, None), ('pair', end - 4, 5, 0)):
        for ici in (False, True):
            m = machine(ici=ici)
            m.symbol = m.load_elf(assemble(out, 'parts', PARTS)).symbol
            m.write_bytes(RAM + 0x400, struct.pack('<256I', *[m.symbol('pair') + 5] * 256))
            m.reset()
            cpu = m.cores[0]
            cpu.vtor, cpu.sp, cpu.xpsr = RAM + 0x400, RAM + 0x2000, 0x41000000
            scs(cpu, 0xD24, 7 << 16)
            start(m, label, r1=r1)
            for _ in range(3):
                if not cpu.ipsr:
                    m.step()
            what = f"{label} with r1 = {r1:#x}, ici={ici}"
            psr = frame(m, cpu)[7]
            if bits is None:
                group.equal((cpu.ipsr, psr & 0x0600FC00), (number, 1 << 11), f"{what}: ITSTATE")       # IT EQ, its only instruction
                    # IT EQ 블록의 유일한 명령
                continue
            group.equal((cpu.ipsr, psr & 0x0600FC00, cpu.regs[1]), (number, bits if ici else 0, r1), f"{what}: ICI bits, base")
            if ici and bits:
                group.raises(lambda: cpu._exc_return(cpu.lr), "cannot continue", what)


# Code for the tests below.  Handler n of the vector table is "bx lr" at handlers + 4 * n; a test looks at the core before it runs.
# 아래 테스트용 코드다. 벡터 테이블의 핸들러 n은 handlers + 4 * n에 있는 "bx lr"이다. 실행 전에 테스트가 코어를 살핀다.
RIG = """
vectors:
    .word 0x20001000, start + 1
    .set n, 2
    .rept 254
    .word handlers + 4 * n + 1
    .set n, n + 1
    .endr
handlers:
    .rept 256
    bx lr
    nop
    .endr
start:
    .rept 64
    nop
    .endr
    b start
.thumb_func
load:       ldr r0, [r1]
            bx lr
.thumb_func
store:      str r0, [r1]
            bx lr
.thumb_func
pushes:     push {r0, r1}
            pop {r0, r1}
            bx lr
.thumb_func
multiple:   ldmia r1, {r2, r3}
            bx lr
.thumb_func
divides:    udiv r0, r0, r1
            bx lr
.thumb_func
jump:       bx r1
.thumb_func
undefined:  udf #7
.thumb_func
coproc:     .inst.w 0xee000a10
.thumb_func
breaks:     bkpt #3
            bx lr
.thumb_func
calls:      svc #5
            bx lr
.thumb_func
user_load:  ldrt r0, [r1]
            bx lr
.thumb_func
sleeps:     wfi
            nop
            b sleeps
.thumb_func
exclusive:  ldrex r0, [r1]
            strex r2, r3, [r1]
            b .
.thumb_func
it_block:   cmp r0, r0
            itttt eq
            addeq r2, #1
            addeq r2, #2
            addeq r2, #4
            addeq r2, #8
            b .
.thumb_func
it_mixed:   cmp r0, r0
            itete eq
            addeq r2, #1
            addne r2, #2
            addeq r2, #4
            addne r2, #8
            b .
"""
MEM, BUS, USAGE = 1 << 16, 1 << 17, 1 << 18                                       # SHCSR enable bits
    # SHCSR의 활성화 비트
SCS = 0xE000E000


def rig(out, ncores=1, **options):
    m = machine(ncores, **options)
    m.symbol = m.load_elf(assemble(out, 'rig', RIG)).symbol
    m.reset()
    return m


def scs(cpu, reg, value=None, size=4):
    if value is None:
        return cpu._scs_read(SCS + reg, size)
    return cpu._scs_write(SCS + reg, size, value)


def start(m, label, cpu=None, **regs):
    cpu = cpu or m.cores[0]
    for name, value in regs.items():
        cpu.regs[int(name[1:])] = value
    cpu.pc = m.symbol(label)
    return cpu


def frame(m, cpu):
    """The 8 words on the stack that the handler returns to."""
    at = cpu.psp if cpu.lr & 4 else cpu.sp
    return [m.read32(at + 4 * i) for i in range(8)]


def test_faults(group, out):
    """Each fault with its handler enabled, disabled (escalated), and inside HardFault (lockup)."""
    faults = (  # label, registers, CCR bits, exception, CFSR, fault address, address of the instruction (None: the label)
                # 레이블, 레지스터, CCR 비트, 예외, CFSR, 결함 주소, 명령 주소(None이면 레이블) 순이다.
        ('load', {'r1': UNMAPPED}, 0, 5, 0x8200, UNMAPPED, None),
        ('store', {'r1': UNMAPPED + 4}, 0, 5, 0x8200, UNMAPPED + 4, None),
        ('store', {'r1': 0x100}, 0, 5, 0x8200, 0x100, None),                      # ROM
            # ROM 영역
        ('load', {'r1': 0xE0000000}, 0, 5, 0x8200, 0xE0000000, None),             # a unit that is not modelled
            # 모델에 없는 장치
        ('jump', {'r1': UNMAPPED | 1}, 0, 5, 0x0100, None, UNMAPPED),
        ('jump', {'r1': 0x40000001}, 0, 4, 0x0001, None, 0x40000000),             # execute never, without an MPU
            # MPU 없이 실행 금지
        ('jump', {'r1': RAM}, 0, 6, 0x20000, None, RAM),                          # T bit
            # T 비트
        ('undefined', {}, 0, 6, 0x10000, None, None),
        ('coproc', {}, 0, 6, 0x80000, None, None),
        ('multiple', {'r1': RAM + 2}, 0, 6, 0x1000000, None, None),
        ('load', {'r1': RAM + 1}, 8, 6, 0x1000000, None, None),
        ('divides', {'r1': 0}, 0x10, 6, 0x2000000, None, None))
    for label, regs, ccr, number, cfsr, address, pc in faults:
        for enabled in (True, False):
            what = f"{label} {regs}, handlers {'on' if enabled else 'off'}"
            m = rig(out)
            cpu = start(m, label, **regs)
            scs(cpu, 0xD14, 0x200 | ccr)
            scs(cpu, 0xD24, MEM | BUS | USAGE if enabled else 0)
            while not cpu.ipsr and cpu.steps < 5:
                m.step()
                cpu._service()
            group.equal(cpu.ipsr, number if enabled else 3, what + ": exception")
            group.equal(scs(cpu, 0xD28), cfsr, what + ": CFSR")
            group.equal(scs(cpu, 0xD2C), 0 if enabled else 1 << 30, what + ": HFSR")
            group.equal(frame(m, cpu)[6], m.symbol(label) - 1 if pc is None else pc, what + ": return address")
            if address is not None:
                group.equal(scs(cpu, 0xD38), address, what + ": fault address")
            scs(cpu, 0xD28, M)                    # write one to clear
                                                  # 1을 써서 지운다.
            group.equal(scs(cpu, 0xD28), 0, what + ": CFSR cleared")
        m = rig(out)
        cpu = m.cores[0]
        cpu.set_pending(-14)
        cpu._service()
        scs(cpu, 0xD14, 0x200 | ccr)
        start(m, label, **regs)
        group.raises(lambda: m.run(5), "lockup", f"{label} {regs} in the NMI handler")
    # BFHFNMIGN: a handler with a negative priority goes on; the status is there
    # BFHFNMIGN이 설정되면 음수 우선순위의 핸들러는 계속 실행되고 상태는 남는다.
    m = rig(out)
    cpu = m.cores[0]
    cpu.set_pending(-14)
    cpu._service()
    scs(cpu, 0xD14, 0x300)
    start(m, 'load', r1=UNMAPPED, r0=5)
    m.step()
    group.check(cpu.ipsr == 2 and cpu.regs[0] == 0 and scs(cpu, 0xD28) == 0x8200, "BFHFNMIGN: the load is ignored")
    # a BKPT: hook, DebugMonitor, HardFault
    # BKPT의 처리 경로는 훅, DebugMonitor, HardFault다.
    for demcr, number, hfsr in ((1 << 16, 12, 0), (0, 3, 1 << 31)):
        m = rig(out)
        cpu = start(m, 'breaks')
        scs(cpu, 0xDFC, demcr)
        m.step()
        cpu._service()
        group.check((cpu.ipsr, scs(cpu, 0xD2C), scs(cpu, 0xD30)) == (number, hfsr, 2), f"BKPT with DEMCR {demcr:#x}")
        group.equal(frame(m, cpu)[6], m.symbol('breaks') - 1, "BKPT: return address")
    # an undefined instruction that is no UDF
    # UDF 이외의 정의되지 않은 명령
    for option, number in (('fault', 6), ('error', None)):
        m = rig(out, undefined=option)
        m.write32(RAM, 0xF120FAA0)                # SADD16: DSP extension
                                                  # SADD16은 DSP 확장 명령이다.
        cpu = start(m, 'jump', r1=RAM | 1)
        scs(cpu, 0xD24, USAGE)
        if number:
            m.run(2)
            group.equal((cpu.active, scs(cpu, 0xD28)), (1 << number, 0x10000), "undefined='fault'")
        else:
            group.raises(lambda: m.run(2), "undefined instruction faa0 f120", "undefined='error'")


def test_priorities(group, out):
    m = rig(out, irqs=40, prio_bits=3)
    cpu = m.cores[0]
    scs(cpu, 0x400, M)
    group.equal(scs(cpu, 0x400), 0xE0E0E0E0, "3 priority bits")
    scs(cpu, 0x402, 0x55, 1)
    group.equal(scs(cpu, 0x400), 0xE040E0E0, "a byte of NVIC_IPR0")
    group.equal(scs(cpu, 0x402, size=2), 0xE040, "a halfword of NVIC_IPR0")
    scs(cpu, 0xD18, M)
    group.equal(scs(cpu, 0xD18), 0x00E0E0E0, "SHPR1: number 7 does not exist")
    scs(cpu, 0x104, M)
    group.equal((scs(cpu, 0x104), scs(cpu, 0x108), scs(cpu, 0x004)), (0xFF, 0, 1), "40 interrupts: ISER1, ISER2, ICTR")
    group.raises(lambda: cpu.set_pending(40), "there is no interrupt", "interrupt 40 of 40")
    group.raises(lambda: scs(cpu, 0x104, size=1), "UNPREDICTABLE", "a byte of NVIC_ISER")
    # grouping: (PRIGROUP, priority of the running one, priority of the pending one) -> preemption
    # 그룹화할 때 (PRIGROUP, 실행 중인 예외의 우선순위, 대기 중인 예외의 우선순위)로 선점 여부를 정한다.
    for group_bits, running, pending, preempts in ((0, 0x40, 0x20, True), (0, 0x40, 0x40, False), (5, 0x40, 0x20, True), (5, 0x60, 0x40, False),
                                                   (4, 0x60, 0x40, True), (6, 0x80, 0x60, True), (7, 0xE0, 0x00, False)):
        m = rig(out, prio_bits=3)
        cpu = m.cores[0]
        scs(cpu, 0xD0C, 0x05FA0000 | group_bits << 8)
        group.equal(scs(cpu, 0xD0C), 0xFA050000 | group_bits << 8, "AIRCR")
        scs(cpu, 0x400, running | pending << 8)
        scs(cpu, 0x100, 3)
        cpu.set_pending(0)
        m.step()                                  # enters, and executes the bx lr of the handler
                                                  # 진입해서 핸들러의 bx lr을 실행한다.
        cpu.reset()
        scs(cpu, 0xD0C, 0x05FA0000 | group_bits << 8)
        scs(cpu, 0x400, running | pending << 8)
        scs(cpu, 0x100, 3)
        cpu.set_pending(0)
        cpu._service()
        m.write_bytes(m.symbol('handlers') + 64, bytes.fromhex('00bf00bf'))       # handler 16: two NOPs
            # 핸들러 16은 NOP 두 개다.
        m.step()
        cpu.set_pending(1)
        cpu._service()
        group.equal(cpu.ipsr, 17 if preempts else 16, f"PRIGROUP {group_bits}: {pending:#x} preempts {running:#x}")
    # among equals the lowest number, and the subpriority decides
    # 동순위에서는 가장 낮은 번호와 하위 우선순위가 선택을 결정한다.
    m = rig(out)
    cpu = m.cores[0]
    scs(cpu, 0xD0C, 0x05FA0700)
    scs(cpu, 0x400, 0x20304030)
    scs(cpu, 0x100, 15)
    for irq in range(4):
        cpu.set_pending(irq)
    order = []
    m.trace = lambda core, pc, text: order.append(cpu.ipsr - 16)
    m.run(4)
    group.equal(order, [3, 0, 2, 1], "order of pending interrupts")
    # BASEPRI, FAULTMASK, PRIMASK: what still comes through
    # BASEPRI, FAULTMASK, PRIMASK를 거쳐도 통과하는 항목
    for setting, passes in (({'basepri': 0x40}, (0x20,)), ({'basepri': 0x20}, ()), ({'primask': 1}, ()), ({'faultmask': 1}, ()), ({}, (0x20, 0x40, 0x60))):
        for priority in (0x20, 0x40, 0x60):
            m = rig(out)
            cpu = m.cores[0]
            for name, value in setting.items():
                setattr(cpu, name, value)
            scs(cpu, 0x400, priority)
            scs(cpu, 0x100, 1)
            cpu.set_pending(0)
            cpu._service()
            group.equal(cpu.ipsr == 16, priority in passes, f"{setting}: an interrupt of priority {priority:#x}")
        cpu.set_pending(-14)
        cpu._service()
        group.equal(cpu.ipsr, 2, f"{setting}: the NMI")
    # FAULTMASK ends with the handler, but not with an NMI
    # FAULTMASK는 핸들러가 끝날 때 해제된다. NMI에서는 예외다.
    for irq, after in ((-14, 1), (0, 0)):
        m = rig(out)
        cpu = m.cores[0]
        scs(cpu, 0x100, 1)
        cpu.set_pending(irq)
        cpu._service()
        cpu._faultmask = 1
        m.step()
        group.equal(cpu.faultmask, after, f"FAULTMASK after the return from {irq}")
    # SVC with interrupts masked is a HardFault that returns behind the SVC
    # 인터럽트가 마스킹된 상태의 SVC는 HardFault를 일으킨 뒤 SVC 다음으로 돌아온다.
    m = rig(out)
    cpu = start(m, 'calls')
    cpu.primask = 1
    m.step()
    group.equal((cpu.ipsr, scs(cpu, 0xD2C), frame(m, cpu)[6]), (3, 1 << 30, m.symbol('calls') + 1), "SVC with PRIMASK set")


def test_entry_and_return(group, out):
    # the frame, with a stack pointer that is no multiple of 8, with and without STKALIGN, on both stacks
    # 두 스택 모두에서 스택 포인터가 8의 배수가 아닐 때 STKALIGN을 켜고 끈 경우의 프레임을 본다.
    for sp, ccr, control in ((RAM + 0x800, 0x200, 0), (RAM + 0x804, 0x200, 0), (RAM + 0x804, 0, 0), (RAM + 0x804, 0x200, 2)):
        m = rig(out)
        cpu = m.cores[0]
        cpu.control = control
        scs(cpu, 0xD14, ccr)
        cpu.sp = sp
        for r in (0, 1, 2, 3, 12):
            cpu.regs[r] = 0x100 + r
        cpu.lr, cpu.flags[:], pc = 0x77, [1, 0, 1, 0, 1], cpu.pc
        cpu.set_pending(-2)
        cpu._service()
        pad = 1 if sp & 4 and ccr else 0
        want = [0x100, 0x101, 0x102, 0x103, 0x10C, 0x77, pc, 0xA9000000 | pad << 9]
        group.equal([hex(x) for x in frame(m, cpu)], [hex(x) for x in want], f"frame, sp {sp:#x} ccr {ccr:#x} control {control}")
        group.equal(cpu.psp if control else cpu.msp, sp - 0x20 - 4 * pad, "stack pointer in the handler")
        group.equal((cpu.lr, cpu.control, cpu.ipsr), (0xFFFFFFFD if control else 0xFFFFFFF9, 0, 14), "EXC_RETURN, CONTROL, IPSR")
        m.step()
        group.equal((cpu.sp, cpu.pc, cpu.ipsr, cpu.control, cpu.lr, [int(x) for x in cpu.flags]), (sp, pc, 0, control, 0x77, [1, 0, 1, 0, 1]),
                    "after the return")
    # an IT block that is interrupted between any two of its instructions
    # IT 블록 안에서 인접한 두 명령 사이마다 인터럽트를 발생시킨다.
    for stop in range(1, 8):
        m = rig(out)
        cpu = start(m, 'it_mixed', r2=0)
        for _ in range(stop):
            m.step()
        cpu.set_pending(-2)
        cpu._service()
        cpu.flags[:] = [0] * 5                    # the handler changes the flags
                                                  # 핸들러가 플래그를 변경한다.
        psr = frame(m, cpu)[7]
        m.run(12)
        group.equal(cpu.regs[2], 5, f"IT block interrupted after {stop} instructions (stacked xPSR {psr:#x})")
        group.equal(psr >> 25 & 3 | psr >> 8 & 0xFC, {2: 0x0B, 3: 0x16, 4: 0x0C, 5: 0x18}.get(stop, 0), "stacked ITSTATE")
    # returns that fail their checks: UsageFault INVPC without a new frame, LR as it was
    # 검사에 실패한 반환은 새 프레임 없이 UsageFault INVPC를 일으킨다. LR은 그대로다.
    for lr, setup, what in ((0xFFFFFFF9, 'inactive', "handler not active"), (0xFFFFFFF5, '', "reserved value"),
                            (0xFFFFFFF9, 'nested', "to thread mode with another exception active"), (0xFFFFFFF1, '', "to handler mode with IPSR 0")):
        m = rig(out)
        cpu = m.cores[0]
        scs(cpu, 0xD24, USAGE)
        scs(cpu, 0xD20, 0x00800000)               # PendSV below UsageFault
                                                  # PendSV가 UsageFault보다 우선순위가 낮다.
        cpu.set_pending(-2)
        cpu._service()
        sp = cpu.sp
        if setup:
            cpu.active = cpu.active | 1 << 15 if setup == 'nested' else 0
            cpu.prio[15] = 0xC0
        cpu.lr = lr
        m.step()
        group.equal((cpu.ipsr, cpu.lr, cpu.sp, scs(cpu, 0xD28)), (6, lr, sp, 0x40000), f"INVPC: {what}")
    m = rig(out)
    cpu = m.cores[0]
    scs(cpu, 0xD14, 0x201)                        # NONBASETHRDENA
                                                  # NONBASETHRDENA 비트
    cpu.set_pending(-2)
    cpu._service()
    cpu.active |= 1 << 15
    m.step()
    group.equal((cpu.ipsr, cpu.active), (0, 1 << 15), "NONBASETHRDENA: thread mode with SysTick active")
    # stacking and unstacking that fail
    # 스택에 쌓거나 꺼내다 실패하는 경우
    for enable, number, pended in ((BUS, 5, 1 << 14), (0, 3, 1 << 14)):
        m = rig(out)
        cpu = m.cores[0]
        scs(cpu, 0xD24, enable)
        scs(cpu, 0xD20, 0x00800000)
        cpu.sp = UNMAPPED + 0x100
        cpu.set_pending(-2)
        cpu._service()
        group.equal((cpu.ipsr, cpu.pending, scs(cpu, 0xD28), scs(cpu, 0xD2C)), (number, pended, 0x1000, 0 if enable else 1 << 30),
                    f"STKERR, handler {'on' if enable else 'off'}")
    m = rig(out)
    cpu = m.cores[0]
    scs(cpu, 0xD24, BUS)
    cpu.sp = UNMAPPED + 0x100
    cpu.set_pending(-14)
    cpu._service()
    group.equal((cpu.ipsr, cpu.pending), (2, 1 << 5), "STKERR while entering the NMI: the NMI first")
    m = rig(out)
    cpu = m.cores[0]
    scs(cpu, 0xD24, BUS)
    cpu.control = 2
    cpu.sp = RAM + 0x800
    scs(cpu, 0xD20, 0x00800000)
    cpu.set_pending(-2)
    cpu._service()
    cpu.psp = UNMAPPED
    m.step()
    group.equal((cpu.ipsr, scs(cpu, 0xD28), cpu.lr), (5, 0x0800, 0xFFFFFFFD), "UNSTKERR")
    m = rig(out)
    cpu = m.cores[0]
    scs(cpu, 0xD08, UNMAPPED)
    cpu.set_pending(-2)
    group.raises(cpu._service, "lockup", "no vector table at all")
    group.equal(scs(cpu, 0xD2C), 2, "VECTTBL")
    # tail-chaining and late arrival, in cycles
    # 꼬리 연결과 늦은 도착을 사이클 단위로 본다.
    m = rig(out, schedule='cycles')
    cpu = m.cores[0]
    scs(cpu, 0x400, 0x00204060)
    scs(cpu, 0x100, 7)
    cpu.pc = m.symbol('start')
    m.run(5)
    cpu.set_pending(0)
    began, seen = cpu.cycles, []
    m.trace = lambda core, pc, text: seen.append((cpu.cycles - began, cpu.ipsr))
    m.run(1)
    cpu.set_pending(1)                            # comes during the entry: goes first, on the same frame
                                                  # 진입 중에 도착해 같은 프레임에서 먼저 실행된다.
    sp = cpu.sp
    m.run(60)
    first = {}
    for clock, number in seen:
        first.setdefault(number, clock)
    group.equal(first, {17: 1 + 12 + 6, 16: 1 + 12 + 6 + 1 + 6, 0: 1 + 12 + 6 + 1 + 6 + 1 + 12}, "clock of the first instruction by exception")
    group.equal(cpu.sp - sp, 0x20, "one frame for both")
    m = rig(out)
    cpu = m.cores[0]
    scs(cpu, 0x100, 3)
    cpu.set_pending(0)
    cpu.set_pending(1)
    cpu._service()
    sp, lr = cpu.sp, cpu.lr
    cpu._regs[14] = lr
    m.write32(sp + 24, 0xDEAD)                    # tail-chaining does not look at the frame
                                                  # 꼬리 연결 때는 프레임을 확인하지 않는다.
    m.step()
    cpu.attn and cpu._service()
    group.equal((cpu.ipsr, cpu.sp, cpu.lr), (17, sp, lr), "tail-chaining")


def test_sleep(group, out):
    for setting, irq, wakes, ipsr in (({'primask': 1}, 0, True, 0), ({'basepri': 0x40}, 0, False, 0), ({}, 0, True, 16), ({'faultmask': 1}, 0, False, 0)):
        m = rig(out)
        cpu = start(m, 'sleeps')
        for name, value in setting.items():
            setattr(cpu, name, value)
        scs(cpu, 0x400, 0x80)
        scs(cpu, 0x100, 1)
        m.step()
        group.check(cpu.sleeping, f"{setting}: asleep")
        cpu.set_pending(irq)
        before = cpu.steps
        cpu._service()
        group.equal((not cpu.sleeping, cpu.ipsr), (wakes, ipsr), f"{setting}: WFI with a pending interrupt")


    # SLEEPONEXIT, and an event from an interrupt that is disabled
    # SLEEPONEXIT와 비활성 인터럽트가 보낸 이벤트
    m = rig(out)
    cpu = m.cores[0]
    scs(cpu, 0xD10, 2)
    cpu.set_pending(-2)
    m.step()
    group.equal((cpu.sleeping, cpu.ipsr), ('wfi', 0), "SLEEPONEXIT")
    m = rig(out)
    cpu = m.cores[0]
    scs(cpu, 0xD10, 0x10)
    cpu._wfe()
    group.equal(cpu.sleeping, 'wfe', "WFE")
    cpu.set_pending(5)
    m.step()
    group.equal(cpu.sleeping, False, "SEVONPEND")


def test_host(group, out):
    """What the user of the simulator sees of an IT block: plain addresses; and replaced code inside one."""
    m = rig(out)
    cpu = start(m, 'it_block', r2=0)
    inside = m.symbol('it_block') - 1 + 6         # the second of four ADDs
                                                  # ADD 네 개 중 두 번째
    group.equal((m.run(10, until=inside), cpu.pc, cpu.regs[15]), ('until', inside, inside), "stopped inside an IT block")
    saved = cpu.regs[:], cpu.xpsr
    cpu.call(m.symbol('store'), 7, RAM)
    cpu.regs, cpu.xpsr = saved
    cpu.regs[3] = 5                               # does not leave the block
                                                  # 블록을 벗어나지 않는다.
    seen = []
    m.trace = lambda core, pc, text: seen.append((pc, text))
    m.run(3)
    group.equal((cpu.regs[2], seen[0]), (15, (inside, 'addeq r2, r2, #2')), "a call() in between, registers saved; trace hook")
    m = rig(out)
    code = m.read_bytes(m.symbol('it_block') - 1, 14)
    m.write_bytes(RAM, code)
    for change, want in ((None, 15), (b'\x10\x32', 29)):                          # the second ADD becomes adds r2, #16
        # 두 번째 ADD가 adds r2, #16으로 바뀐다.
        if change:
            m.cores[0]._access[4](RAM + 6, int.from_bytes(change, 'little'))
        cpu = start(m, 'start', r2=0)
        cpu.pc = RAM
        m.run(8)
        group.equal(cpu.regs[2], want, "code replaced inside an IT block" if change else "code in RAM")
    cpu = start(m, 'load', r1=UNMAPPED)
    error = group.raises(lambda: cpu.call(m.symbol('load') , 0, UNMAPPED, max_steps=0), "did not return", "a call that does not return")
    group.check(error and 'cfsr' in error.report and 'basepri' in error.report, "the report has the fault status")


# ---- MPU --------------------------------------------------------------------------------------------------------------
# ---- MPU 검사

def region(cpu, number, base, bits, access, xn=0, srd=0):
    scs(cpu, 0xD9C, base | 0x10 | number)
    scs(cpu, 0xDA0, xn << 28 | access << 24 | srd << 8 | bits - 1 << 1 | 1)


def test_mpu(group, out):
    def attempt(m, label, address, control, number=0):
        """Runs load or store at an address: None, or (exception, CFSR, fault address)."""
        cpu = start(m, label, r1=address)
        cpu.control = control
        scs(cpu, 0xD28, M)
        m.step()
        if not cpu.ipsr:
            cpu.control = 0
            return None
        result = cpu.ipsr, scs(cpu, 0xD28), scs(cpu, 0xD34)
        cpu.active, cpu.ipsr = 0, 0
        cpu.control = 0
        cpu.sp = RAM + 0x1000
        return result

    m = rig(out, mpu=True)
    cpu = m.cores[0]
    group.equal(scs(cpu, 0xD90), 0x800, "MPU_TYPE")
    scs(cpu, 0xD24, MEM | BUS)
    region(cpu, 0, 0, 14, 6)                      # code, read-only
                                                  # 읽기 전용 코드
    region(cpu, 1, RAM, 12, 3)                    # everybody
                                                  # 누구나 가능
    region(cpu, 2, RAM + 0x400, 5, 6)             # 32 bytes read-only above it
                                                  # 그 위의 32바이트는 읽기 전용이다.
    region(cpu, 3, RAM + 0x800, 8, 1, srd=0b10)   # 256 bytes for privileged code, without the second 32
                                                  # 특권 코드용 256바이트 중 두 번째 32바이트는 제외한다.
    scs(cpu, 0xD94, 5)
    P, U = 0, 1                                   # CONTROL
                                                  # CONTROL 레지스터
    denied = lambda address: (4, 0x82, address)
    for label, address, control, want in (
            ('load', RAM + 0x400, U, None), ('store', RAM + 0x400, P, denied(RAM + 0x400)), ('store', RAM + 0x41C, U, denied(RAM + 0x41C)),
            ('store', RAM + 0x420, U, None), ('store', RAM + 0x3FC, U, None), ('load', RAM + 0x800, U, denied(RAM + 0x800)),
            ('load', RAM + 0x800, P, None), ('load', RAM + 0x820, U, None), ('load', RAM + 0x840, U, denied(RAM + 0x840)),
            ('load', RAM + 0x1000, U, denied(RAM + 0x1000)), ('load', RAM + 0x1000, P, None),
            ('user_load', RAM + 0x800, P, denied(RAM + 0x800)), ('user_load', RAM + 0x400, P, None),
            ('load', RAM + 0x3FE, U, None), ('store', RAM + 0x3FE, U, denied(RAM + 0x400)),
            ('load', SCS + 0xD00, U, (5, 0x8200, SCS + 0xD00)), ('load', SCS + 0xD00, P, None), ('store', 0x200, P, denied(0x200))):
        group.equal(attempt(m, label, address, control), want, f"{label} at {address:#x}, control {control}")
    scs(cpu, 0xD14, 0x202)                        # USERSETMPEND
                                                  # USERSETMPEND 비트
    cpu.regs[0] = 3
    group.equal((attempt(m, 'store', SCS + 0xF00, U), cpu.pending), (None, 1 << 19), "STIR from unprivileged code")
    cpu.pending = 0
    # execute never
    # 실행 금지
    region(cpu, 4, RAM + 0xC00, 7, 3, xn=1)
    group.equal(attempt(m, 'jump', RAM + 0xC01, P), None, "the jump itself")
    m.step()
    group.equal((cpu.ipsr, scs(cpu, 0xD28), frame(m, cpu)[6]), (4, 1, RAM + 0xC00), "IACCVIOL")
    # HFNMIENA; and stacking into a forbidden place
    # HFNMIENA와 금지된 위치에 프레임을 쌓는 경우
    for ctrl, value in ((5, 0), (7, None)):
        m = rig(out, mpu=True)
        cpu = m.cores[0]
        region(cpu, 0, 0, 14, 6)
        region(cpu, 1, RAM, 12, 3)
        region(cpu, 2, RAM + 0x400, 5, 0)
        scs(cpu, 0xD94, ctrl)
        cpu.set_pending(-14)
        m.step()
        cpu.set_pending(-14)
        cpu._service()
        start(m, 'load', r1=RAM + 0x400)
        if value is None:
            group.raises(m.step, "lockup", "HFNMIENA: the MPU holds in the NMI handler")
        else:
            m.step()
            group.equal(cpu.regs[0], value, "without HFNMIENA it does not")
    m = rig(out, mpu=True)
    cpu = m.cores[0]
    region(cpu, 0, 0, 14, 6)
    region(cpu, 1, RAM, 10, 3)
    scs(cpu, 0xD94, 5)
    scs(cpu, 0xD24, MEM)
    scs(cpu, 0xD20, 0x00800000)
    cpu.psp = 0x100
    cpu.control = 3
    cpu.set_pending(-2)
    cpu._service()
    group.equal((cpu.ipsr, scs(cpu, 0xD28), cpu.pending, cpu.lr), (4, 0x10, 1 << 14, 0xFFFFFFFD), "MSTKERR")
    for value, what in ((3 << 24 | 3 << 1 | 1, "16 bytes"), (3 << 24 | 1 << 8 | 6 << 1 | 1, "subregions in 128 bytes"), (4 << 24 | 9 << 1 | 1, "AP 4")):
        group.raises(lambda: scs(cpu, 0xDA0, value), "MPU_RASR", what)
    scs(cpu, 0xD98, 0)
    scs(cpu, 0xDA4, RAM | 0x15)
    scs(cpu, 0xDA8, 3 << 24 | 9 << 1)
    group.equal((scs(cpu, 0xD98), scs(cpu, 0xDB4), scs(cpu, 0xDA0)), (5, RAM | 5, 3 << 24 | 9 << 1), "the aliases of RBAR and RASR")


# ---- several cores ------------------------------------------------------------------------------------------------------
# ---- 여러 코어

LOCK = """
.word 0x20001000, start + 1
.thumb_func
start:  movw r4, #400
again:  ldr  r1, =0x20000100
1:      ldrex r0, [r1]
        cmp  r0, #0
        bne  1b
        mov  r0, #1
        strex r2, r0, [r1]
        cmp  r2, #0
        bne  1b
        dmb
        ldr  r0, [r1, #64]
        nop
        adds r0, #1
        str  r0, [r1, #64]
        dmb
        movs r0, #0
        str  r0, [r1]
        subs r4, #1
        bne  again
        cpsid i
        wfi
        b    .
"""


def test_exclusive(group, out):
    # two cores: both load, then both store
    # 두 코어가 모두 읽은 뒤 둘 다 저장한다.
    for monitor, results in ((False, [0, 0]), (True, [0, 1])):
        m = rig(out, 2, global_monitor=monitor)
        for cpu in m.cores:
            start(m, 'exclusive', cpu, r1=RAM + 0x100, r3=cpu.index + 1)
        m.run(2)
        group.equal([cpu.regs[2] for cpu in m.cores], results, f"STREX of two cores, monitor: {monitor}")
        group.equal(m.read32(RAM + 0x100), 1 if monitor else 2, "the word")
    # what takes the tag away: a store of another core, a write of the host (DMA), an exception; not an own store nearby
    # 다른 코어의 저장, 호스트 쓰기(DMA), 예외가 태그를 지운다. 같은 코어가 인근에 저장할 때는 유지된다.
    def one(between, monitor=True, address=RAM + 0x100):
        m = rig(out, 2, global_monitor=monitor)
        cpu = start(m, 'exclusive', r1=address, r3=5)
        m.cores[1].halted = True
        m.step()
        between(m, cpu)
        while cpu.pc != m.symbol('exclusive') - 1 + 8:
            m.step()
        return cpu.regs[2]
    group.equal(one(lambda m, cpu: None), 0, "nothing between")
    group.equal(one(lambda m, cpu: m.cores[1]._access[3](RAM + 0x103, 0)), 1, "a byte written by the other core")
    group.equal(one(lambda m, cpu: m.cores[1]._access[3](RAM + 0x103, 0), monitor=False), 0, "the same without a global monitor")
    group.equal(one(lambda m, cpu: m.cores[1]._access[5](RAM + 0x108, 0)), 0, "another granule")
    group.equal(one(lambda m, cpu: m.write32(RAM + 0x100, 9)), 1, "a write of the host")
    group.equal(one(lambda m, cpu: cpu.set_pending(-2), monitor=False), 1, "an exception between, local monitor")
    m = rig(out)
    cpu = start(m, 'exclusive', r1=RAM + 0x102)
    m.step()
    group.equal((cpu.ipsr, scs(cpu, 0xD28)), (3, 0x1000000), "LDREX, unaligned")
    # the word shares its page with code that is replaced meanwhile
    # 워드와 같은 페이지에 있는 코드가 그사이에 교체된다.
    m = rig(out, 2, global_monitor=True)
    m.write_bytes(RAM + 0x140, m.read_bytes(m.symbol('exclusive') - 1, 12))
    m.cores[1].halted = True
    cpu = start(m, 'exclusive', r1=RAM + 0x100, r3=5)
    cpu.pc = RAM + 0x140
    m.step()
    m.cores[1]._access[4](RAM + 0x140, 0xBF00)    # the LDREX, which has been executed
                                                  # 이미 실행한 LDREX 명령
    m.cores[1]._access[5](RAM + 0x100, 0)
    m.step()
    group.equal(cpu.regs[2], 1, "a store of the other core after code in the same page was replaced")
    group.raises(lambda: one(lambda m, cpu: None, address=SCS), "exclusive access to device memory", "LDREX of a system register")
    # a lock: holds on two and three cores with the monitor, is broken without it
    # 모니터가 있으면 코어 두 개와 세 개에서 잠금이 유지되며 없으면 깨진다.
    elf = assemble(out, 'lock', LOCK)
    for ncores, schedule, seed in ((2, 'lockstep', 1), (2, 'cycles', 1), (3, 'random', 7), (3, 'cycles', 1)):
        for monitor in (True, False):
            m = machine(ncores, schedule=schedule, seed=seed, global_monitor=monitor)
            m.load_elf(elf)
            m.reset()
            end, count = m.run(3_000_000), m.read32(RAM + 0x140)
            if monitor:
                group.equal((end, count), ('idle', 400 * ncores), f"LDREX lock, {ncores} cores, {schedule}")
            else:
                group.check(count < 400 * ncores, f"LDREX lock without a global monitor must fail: {ncores} cores, {schedule}: {count}")


# ---- registers and time ---------------------------------------------------------------------------------------------------
# ---- 레지스터와 시간

def test_registers(group, out):
    m = rig(out)
    cpu = m.cores[0]
    for reg, value in ((0xD00, 0x412FC230), (0x004, 7), (0xD14, 0x200), (0xD90, 0), (0xD04, 0), (0xDFC, 0)):
        group.equal(scs(cpu, reg), value, f"register {reg:#x} after reset")
    for irq in (0, 31, 32, 100, 239):
        scs(cpu, 0x100 + irq // 32 * 4, 1 << irq % 32)
        scs(cpu, 0xF00, irq)                      # STIR
                                                  # STIR 레지스터
        group.equal((scs(cpu, 0x200 + irq // 32 * 4), scs(cpu, 0xD04) >> 12 & 0x1FF), (1 << irq % 32, irq + 16), f"interrupt {irq} pending")
        cpu._service()
        group.equal((cpu.ipsr, scs(cpu, 0x300 + irq // 32 * 4), scs(cpu, 0xD04) & 0xFFF), (irq + 16, 1 << irq % 32, 0x800 | irq + 16), f"interrupt {irq} active")
        m.step()
        at, bit = irq // 32 * 4, 1 << irq % 32
        scs(cpu, 0x180 + at, bit)                 # ICER, then ISPR and ICPR
                                                  # ICER 다음에 ISPR과 ICPR 순이다.
        scs(cpu, 0x200 + at, bit)
        group.equal((scs(cpu, 0x100 + at), scs(cpu, 0x180 + at), scs(cpu, 0x200 + at), cpu.pending), (0, 0, bit, 1 << irq + 16), f"interrupt {irq}: ICER, ISPR")
        scs(cpu, 0x280 + at, bit)
        group.equal((scs(cpu, 0x200 + at), cpu.pending), (0, 0), f"interrupt {irq}: ICPR")
    scs(cpu, 0xD24, 1 << 15 | 7 << 16 | 1 << 11)
    group.equal((cpu.pending, cpu.active, scs(cpu, 0xD24)), (1 << 11, 1 << 15, 1 << 15 | 7 << 16 | 1 << 11), "SHCSR")
    scs(cpu, 0xD24, 0)
    scs(cpu, 0xD08, 0x2000007F)
    group.equal(scs(cpu, 0xD08), 0x20000000, "VTOR: bits 6:0 do not exist")
    for irqs, size in ((16, 128), (17, 256), (48, 256), (49, 512), (112, 512), (240, 1024)):
        one = rig(out, irqs=irqs).cores[0]
        scs(one, 0xD08, RAM + size)
        group.equal(scs(one, 0xD08), RAM + size, f"VTOR with {irqs} interrupts")
        if size > 128:
            group.raises(lambda: scs(one, 0xD08, RAM + size // 2), f"no multiple of {size}", f"VTOR with {irqs} interrupts")
    # every core has a table of its own: here entry n of the second one leads to handler n + 100
    # 코어마다 자체 테이블이 있다. 여기서 두 번째 테이블의 항목 n은 핸들러 n + 100으로 이어진다.
    m = rig(out, 2)
    m.write_bytes(RAM + 0x2000, struct.pack('<256I', *(m.symbol('handlers') + 4 * (n + 100) | 1 for n in range(256))))
    scs(m.cores[1], 0xD08, RAM + 0x2000)
    for one, shift in zip(m.cores, (0, 100)):
        start(m, 'start', one)
        scs(one, 0x100, 1)
        scs(one, 0x200, 1)
        one._service()
        group.equal((one.ipsr, one.pc), (16, m.symbol('handlers') + 4 * (16 + shift)), f"core {one.index}: handler from its own table")
    for value in (1, 2):
        group.raises(lambda: scs(cpu, 0xD0C, 0x05FA0000 | value), "AIRCR", f"AIRCR bit {value - 1}")
    scs(cpu, 0xD0C, 0x12340700)
    group.equal(scs(cpu, 0xD0C), 0xFA050000, "AIRCR without its key")
    # the cycle counter needs DEMCR.TRCENA
    # 사이클 카운터에는 DEMCR.TRCENA가 필요하다.
    m = rig(out)
    cpu = m.cores[0]
    write, read = cpu._access[5], cpu._access[2]
    write(0xE0001000, 1)
    m.run(10)
    group.equal((read(0xE0001000), read(0xE0001004)), (0, 0), "DWT without TRCENA")
    scs(cpu, 0xDFC, 1 << 24)
    write(0xE0001004, 100)
    write(0xE0001000, 1)
    m.run(10)
    group.equal((read(0xE0001000), read(0xE0001004)), (0x40000001, 110), "CYCCNT")
    write(0xE0001000, 0)
    m.run(10)
    group.equal(read(0xE0001004), 110, "CYCCNT stopped")
    write(0xE0001000, 1)
    m.run(5)
    scs(cpu, 0xDFC, 0)
    m.run(10)
    group.equal((read(0xE0001000), read(0xE0001004)), (0, 0), "DWT behind TRCENA again")
    scs(cpu, 0xDFC, 1 << 24)
    group.equal((read(0xE0001000), read(0xE0001004)), (0x40000001, 115), "CYCCNT has stood still without TRCENA")
    m.run(5)
    group.equal(read(0xE0001004), 120, "CYCCNT goes on with TRCENA")
    m = rig(out, cycle_counter=False)
    cpu = m.cores[0]
    write, read = cpu._access[5], cpu._access[2]
    scs(cpu, 0xDFC, 1 << 24)
    write(0xE0001000, 0)
    write(0xE0001004, 100)
    m.run(10)
    group.equal((read(0xE0001000), read(0xE0001004)), (0x42000000, 0), "a DWT without CYCCNT: NOCYCCNT")
    group.raises(lambda: write(0xE0001000, 1), "without a cycle counter", "CYCCNTENA of a DWT without CYCCNT")
    for options, why in (({'irqs': 241}, "240 interrupts"), ({'prio_bits': 2}, "priority bits"), ({'cpu': 'cortex-m9'}, "unknown cpu"),
                         ({'cpu': 'cortex-m0', 'mpu': True}, "does not have"), ({'cpu': 'cortex-m0plus', 'irqs': 8}, "does not have"),
                         ({'cpu': 'cortex-m0', 'ici': True}, "does not have"), ({'cpu': 'cortex-m0', 'cycle_counter': False}, "does not have")):
        group.raises(lambda: Machine(**{'cpu': 'cortex-m3', **options}), why, f"Machine({options})")
    group.check(Machine(cpu='cortex-m0plus').m0plus and not Machine(cpu='cortex-m0').m0plus and Machine(vtor=True).cpu == 'cortex-m0plus', "names of the other CPUs")


# Cycles of table 3-1 of the TRM; P = 2, for LDR PC and TBB 3 (see thumb2.py).
# TRM 표 3-1의 사이클 수다. P = 2이며 LDR PC와 TBB에서는 3이다(thumb2.py 참조).
CYCLES = (("adds r0, r1, r2", 1), ("add.w r0, r1, r2, lsl #3", 1), ("mul r0, r1, r2", 1), ("mla r0, r1, r2, r3", 2), ("umull r0, r1, r2, r3", 5),
          ("umlal r0, r1, r2, r3", 7), ("udiv r0, r1, r2", 12), ("ldr r0, [r7]", 2), ("ldr.w r0, [r7, #1]", 4), ("ldr.w r0, [r7, #2]", 3),
          ("ldrh.w r0, [r7, #1]", 3), ("str r0, [r7]", 2), ("ldrd r0, r1, [r7]", 3), ("ldmia.w r7, {r0-r3}", 5), ("push {r0-r3}", 5), ("pop {r0-r3}", 5),
          ("b 1f; 1:", 3), ("bl 1f; 1:", 3), ("beq 1f; 1:", 3), ("bne 1f; 1:", 1), ("cbz r3, 1f; nop; 1:", 3), ("cbnz r3, 1f; nop; 1:", 2),
          ("it eq; moveq r0, #1", 2), ("it ne; ldrne r0, [r7]", 2), ("ite eq; ldreq r0, [r7]; ldrne r0, [r7]", 4), ("mrs r0, primask", 2), ("cpsie i", 2), ("dmb", 1),
          ("isb", 3), ("ldrex r0, [r7]", 2), ("clrex", 1), ("nop", 1), ("tbb [pc, r3]; .byte 1, 0", 6), ("ldr.w pc, [pc, #0]; .word 1f + 1; 1:", 5))


def test_cycles(group, out):
    source = [f".balign 4\n.thumb_func\nc{i}: {text.replace('1f', f'e{i}').replace('1:', '')}\ne{i}: nop\n b ." for i, (text, _) in enumerate(CYCLES)]
    m = machine(schedule='cycles')
    elf = m.load_elf(assemble(out, 'cycles', '\n'.join(source) + '\n'))
    for i, (text, want) in enumerate(CYCLES):
        cpu = m.cores[0]
        cpu.reset()
        cpu.sp, cpu.pc, cpu.regs[7], cpu.xpsr = RAM + 0x1000, elf.symbol(f"c{i}"), RAM, 0x41000000
        clock = cpu.cycles
        end = m.run(100, until=elf.symbol(f"e{i}"))
        group.equal((end, cpu.cycles - clock), ('until', want), text)


# ---- programs --------------------------------------------------------------------------------------------------------
# ---- 프로그램

def build(out, name, source, level, defines=()):
    elf = os.path.join(out, f"{name}{level}.elf")
    crt = harness.CRT
    harness.tool(harness.ARM_CC, *CPU, *harness.C_FLAGS, level, '-ffreestanding', '-nostdlib', *defines, f"-Wl,-T,{os.path.join(crt, 'link.ld')}",
                 '-o', elf, os.path.join(crt, 'start.S'), os.path.join(crt, 'out.c'), source, '-lgcc')
    return elf


def test_programs(group, out, quick, seed=1):
    steps = 0
    defines = ('-DQUICK=1',) if quick else ()
    for source in sorted(glob.glob(os.path.join(harness.HERE, 'ctests', '*.c'))):
        name = os.path.splitext(os.path.basename(source))[0]
        want = harness.run_host(harness.build_host(out, name, source, '-O1', defines))
        for level in ('-O0', '-Os', '-O2'):
            elf = build(out, name, source, level, defines)
            for options in ({}, {'schedule': 'cycles'}, {'control': 1, 'mpu': True}) if name in ('t_struct', 't_fmt') else ({},):
                output, status, reason, count = harness.run_arm(elf, cpu='cortex-m3', **options)
                steps += count
                group.check((output, (status or 0) & 0xFF, reason) == (*want, 'exit'),
                            f"{name} {level} {options}: {reason[:300]}, {harness.first_difference(output, want[0])}")
    for number in range(2 if quick else 8):
        text, names = fuzzgen.generate(seed * 7000 + number, 0, 20)
        source = harness.write_if_changed(os.path.join(out, f"fuzz{number}.c"), text)
        want = harness.run_host(harness.build_host(out, f"fuzz{number}", source, '-O0'))
        for level in ('-O0', '-Os', '-O2'):
            output, _, reason, count = harness.run_arm(build(out, f"fuzz{number}", source, level), cpu='cortex-m3')
            steps += count
            group.check((output, reason) == (want[0], 'exit'), f"fuzz{number} {level}: {reason[:300]}, {harness.first_difference(output, want[0])}")
    group.note(f"{steps / 1e6:.1f} M instructions simulated")


def test_interrupted(group, out, quick):
    """A program that is interrupted after every few instructions gives the same result: frames, IT state, tail-chaining."""
    source = os.path.join(harness.HERE, 'ctests', 't_sort.c')
    elf = build(out, 'sort', source, '-O2', ('-DQUICK=1',))
    want = harness.run_arm(elf, cpu='cortex-m3')
    handler = struct.pack('<8H', 0xF04F, 0x30FF, 0x4601, 0x4602, 0x4603, 0x4684, 0x1C40, 0x4770)     # r0-r3, r12 = -1; adds r0, #1; bx lr
        # r0~r3과 r12를 -1로 설정한 뒤 adds r0, #1과 bx lr을 실행한다.
    for seed in range(2 if quick else 8):
        m, _, console = harness.machine_for(elf, fill=0xA5, cpu='cortex-m3', schedule='lockstep' if seed & 1 else 'cycles')
        cpu, rng, entries = m.cores[0], random.Random(seed), []
        m.map_ram(0x10000000, 0x1000)
        m.write_bytes(0x10000800, handler)
        for number in range(256):
            m.write32(0x10000000 + 4 * number, 0x10000801)
        cpu.vtor = 0x10000000
        cpu.enabled |= 0xFF << 16
        cpu.prio[16:24] = [0x10 * rng.randrange(8) for _ in range(8)]

        def tick():
            entries.append(cpu._regs[15] >> 32)
            cpu.set_pending(rng.randrange(8))
            m.at(m.steps + rng.randrange(1, 60), tick)
        m.at(100, tick)
        try:
            reason = m.run(harness.MAX_STEPS)
        except EmuError as error:
            reason = error.report
        group.check((bytes(console.data), m.exit_code, reason) == want[:3], f"t_sort with interrupts, seed {seed}: {reason[:600]}")
        group.check(any(entries), f"seed {seed}: some of {len(entries)} interrupts came inside an IT block")


# ---- firmware images --------------------------------------------------------------------------------------------------------
# ---- 펌웨어 이미지

def run_firmware(stub, elf, schedule='lockstep', seed=1, limit=20_000_000):
    """A firmware image of a board with the placeholder chip kwref_arm and Cortex-M3 cores (samples/smp_demo), from reset through
    the stub of tests/target/kernel, until every core has worked and three samples have arrived.  Returns (good, text)."""
    with open(os.path.join(os.path.dirname(elf), 'kw_autoconf.cmake'), encoding='utf-8') as file:
        cores = int(re.search(r'set\(CFG_NUM_CORES "(\d+)"\)', file.read())[1])
    m = Machine(cores, cpu='cortex-m3', irqs=32, prio_bits=3, schedule=schedule, seed=seed)
    for base, size in ((0x10000000, 0x20000), (RAM, 0x10000)):
        m.map_ram(base, size, 0xA5)
    m.map_rom(0, 0x4000)
    m.map_mmio(0x40000000, 0x1000)                # clock controller
                                                  # 클록 컨트롤러
    m.map_mmio(0x40001000, 8, lambda addr, size, core: core if addr & 4 == 0 else cores)       # what the stub asks: core, cores
        # 스텁이 요청하는 값은 core와 cores다.

    def control(addr, size, value, core):         # soc/kwref_arm/kw_soc.h: 4 raises, 8 clears the interrupt between cores
                                                  # soc/kwref_arm/kw_soc.h에서 4는 코어 간 인터럽트를 발생시키고 8은 해제한다.
        for cpu in m.cores:
            if value >> cpu.index & 1 and addr & 0xFF in (4, 8):
                (cpu.set_pending if addr & 0xFF == 4 else cpu.clear_pending)(31)
    m.map_mmio(0x4000B000, 0x20, lambda addr, size, core: core if addr & 0xFF == 0 else 0, control)
    m.load_elf(stub)
    symbol = m.load_elf(elf).symbol
    faults = []
    m.on_fault = lambda cpu, why: faults.append(f"core {cpu.index}: {why}")
    m.reset()
    if m.run(1_000_000, until=symbol('main')) != 'until':                          # before that the counters are junk
        # 그전에는 카운터 값이 무의미하다.
        return False, f"{os.path.basename(elf)}, {schedule}: main() is not reached {faults[:3]}"
    done, samples, end = symbol('work_done'), symbol('samples_received'), 'max_steps'

    def counters():
        return [m.read32(done + 4 * i) for i in range(cores)], m.read32(samples)
    started = counters()
    while end == 'max_steps' and m.steps < limit and not faults and not (counters()[1] >= 3 and all(counters()[0])):
        end = m.run(20_000)
    work, received = counters()
    good = started == ([0] * cores, 0) and end == 'max_steps' and not faults and received >= 3 and all(work)
    return good, f"{os.path.basename(elf)}, {cores} cores, {schedule}: {m.steps} steps, work {work}, {received} samples {faults[:3]}"


def run(out, quick, seed=1):
    def decoder_32(group, out):
        test_decoder_32(group, out, 6 if quick else 48)

    def programs(group, out):
        test_programs(group, out, quick, seed)

    def interrupted(group, out):
        test_interrupted(group, out, quick)
    groups = []
    for name, *tests in (("Cortex-M3: decoder vs objdump", test_decoder_16, decoder_32), ("Cortex-M3: data processing vs manual", test_data_processing),
                         ("Cortex-M3: directed cases", test_cases, test_it), ("Cortex-M3: faults", test_faults, test_ici),
                         ("Cortex-M3: priorities, entry, return", test_priorities, test_entry_and_return, test_sleep, test_host), ("Cortex-M3: MPU", test_mpu),
                         ("Cortex-M3: exclusive accesses", test_exclusive), ("Cortex-M3: registers and cycles", test_registers, test_cycles),
                         ("Cortex-M3: programs vs host", programs, interrupted)):
        groups += harness.run_tests(name, out, *tests)
    return groups


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    failed = 0
    for path in sys.argv[2:]:
        for plan in ('lockstep', 'cycles', 'random'):
            ok, line = run_firmware(sys.argv[1], path, plan)
            failed += not ok
            print('ok    ' if ok else 'FAILED', line, flush=True)
    sys.exit(failed != 0)

"""The instruction set against independent references.

Decoder  The disassembly of every 16-bit encoding, and of many BL, MSR, MRS and barrier encodings, must be
         the one of arm-none-eabi-objdump.  objdump knows later architectures as well, so this file says which
         encodings ARMv6-M leaves UNDEFINED and which ones its manual calls UNPREDICTABLE.
ALU      Every data processing instruction on boundary operands, against the definitions of AddWithCarry(),
         LSL_C(), LSR_C(), ASR_C() and ROR_C() in the manual.  The definitions are computed here in the most
         literal way (shifts go one bit at a time), not in the way the simulator does it.
Timing   The cycle counts in table 3-1 of the Cortex-M0 and Cortex-M0+ Technical Reference Manuals.
"""
import os
import re
import struct

import harness
from kwemu import EmuError, Machine

M = 0xFFFFFFFF

# ---- decoder ------------------------------------------------------------------------------------------------
# ---- 디코더

UNDEFINED = ('undefined', 'cbz', 'cbnz', 'hlt', 'setpan', 'setend')       # objdump's names; not in ARMv6-M
    # objdump가 쓰는 이름이다. ARMv6-M에는 없다.
SPECIAL = {0: 'cpsr', 1: 'iapsr', 2: 'eapsr', 3: 'psr', 5: 'ipsr', 6: 'epsr', 7: 'iepsr', 8: 'msp', 9: 'psp',
           16: 'primask', 20: 'control'}
SPELLING = ((r'\bsl\b', 'r10'), (r'\bfp\b', 'r11'), (r'\bip\b', 'r12'),   # objdump -> kwemu
    # objdump에서 kwemu로 변환한다.
            (r'^negs\b', 'rsbs'), (r'^sevl', 'hint 5'), (r'^nop \{(\d+)\}', r'hint \1'),
            (r'^add r\d, pc, \d+ \((adr .*)\)', r'\1'), (r'^nop \(mov r8, r8\)', 'mov r8, r8'),
            (r'^(ldr .*) \((\d+)\)', r'\1 \2'), (r'^(b\w*)\.n\b', r'\1'), (r'^(dsb|dmb|isb)\b.*', r'\1'),
            (r'^(p?ssbb|dfb)$', 'dsb'),                                   # ARMv8 names of DSB with options 0, 4, 12
                # 옵션이 0, 4, 12인 DSB의 ARMv8 이름
            (r'\bcpsr(_f)?\b', 'apsr'), (r'\bpsr\b', 'xpsr'))


def is_it(hw):
    return hw >> 8 == 0xBF and hw & 15 != 0       # IT, ARMv7-M; objdump would carry its state along
                                                  # ARMv7-M의 IT다. objdump가 상태를 계속 유지할 수 있다.


def unpredictable(hw):
    """16-bit encodings of ARMv6-M instructions whose operands the manual calls UNPREDICTABLE."""
    return (hw & 0xFFC0 == 0x4500 or                                                      # CMP (T2), both low
        # CMP(T2)의 두 피연산자가 모두 하위 레지스터다.
            hw >> 8 == 0x45 and (hw & 0x87 == 0x87 or hw & 0x78 == 0x78) or               # CMP with PC
                # PC를 쓰는 CMP
            hw >> 8 == 0x47 and hw & 7 != 0 or hw in (0x4778, 0x47F8, 0x44FF) or          # BX PC, BLX PC, ADD PC, PC
                # BX PC, BLX PC, ADD PC, PC 명령
            hw in (0xB400, 0xBC00) or hw & 0xF0FF == 0xC000 or                            # empty register lists
                # 빈 레지스터 목록
            hw & 0xFFE0 == 0xB660 and hw & 0xFFEF != 0xB662)                              # CPS without 'i'
                # 'i'가 없는 CPS


def normalised(text):
    text = re.sub(r'@ 0x[0-9a-f]+$', '', text.lower())    # objdump repeats immediates in hexadecimal
                                                          # objdump는 즉시값을 16진수로 한 번 더 표시한다.
    text = re.sub(r'0x([0-9a-f]+)', lambda match: str(int(match.group(1), 16)), text)
    text = re.sub(r'\s+', ' ', re.sub(r'[#;@]', ' ', text)).strip()
    for pattern, replacement in SPELLING:
        text = re.sub(pattern, replacement, text)
    return text


def objdump(out, name, image):
    """{address: normalised text} of a raw Thumb image."""
    path = os.path.join(out, name)
    with open(path, 'wb') as file:
        file.write(image)
    listing = harness.tool('arm-none-eabi-objdump', '-D', '-z', '-b', 'binary', '-m', 'arm', '-M', 'force-thumb', path)
    lines = re.findall(r'^\s*([0-9a-f]+):\t[^\t]*\t(.*)$', listing.stdout.decode(), re.M)
    return {int(addr, 16): normalised('undefined' if '<UNDEFINED>' in text else text) for addr, text in lines}


def decoded(cpu, addr):
    """The simulator's normalised text for the instruction at addr."""
    try:
        op = cpu._decode(addr)
    except EmuError as error:
        return 'unpredictable' if 'UNPREDICTABLE' in error.reason else error.reason
    if op.size != (4 if cpu.machine.read16(addr) >= 0xE800 else 2):
        return f"{op.text} with a length of {op.size} bytes"
    return 'undefined' if op.text.endswith('undefined') else normalised(op.text)


def test_decoder(out):
    group = harness.Group("decoder vs objdump")
    image = struct.pack("<59392H", *(0xBF00 if is_it(hw) else hw for hw in range(0xE800)))
    want = objdump(out, "decode16.bin", image)
    machine = Machine()
    machine.map_rom(0, struct.pack("<59392H", *range(0xE800)))
    cpu = machine.cores[0]
    for top in range(0xE8):                               # one check for the 256 encodings of each leading byte
                                                          # 첫 바이트마다 256가지 인코딩을 한 번에 검사한다.
        wrong = []
        for hw in range(top << 8, top + 1 << 8):
            expected = ('unpredictable' if unpredictable(hw) else
                        'undefined' if is_it(hw) or want[2 * hw].split()[0] in UNDEFINED else want[2 * hw])
            got = decoded(cpu, 2 * hw)
            if got != expected:
                wrong.append(f"{hw:04x}: kwemu '{got}', objdump '{want[2 * hw]}', expected '{expected}'")
        group.check(not wrong, f"encodings {top:02x}00-{top:02x}ff: {len(wrong)} differ, first {wrong[:3]}")

    # 32-bit: BL with every S, J1, J2 and offsets of all sizes; special registers; barriers with every option
    # 32비트 명령은 S, J1, J2의 모든 조합과 모든 크기의 오프셋을 쓰는 BL, 특수 레지스터, 모든 옵션을 쓰는 배리어를 확인한다.
    offsets = [0, 1, 2, 0x155, 0x2AA, 0x3FF, 0x400, 0x555, 0x7FE, 0x7FF]
    pairs = {"BL": [(0xF000 | s << 10 | high & 0x3FF, 0xD000 | j << 11 & 0x2800 | j << 12 & 0x2000 | low)
                    for s in (0, 1) for j in range(4) for high in offsets for low in offsets],
             "MSR": [(0xF380 | n, 0x8800 | sysm) for sysm in SPECIAL for n in (*range(13), 14)],
             "MRS": [(0xF3EF, 0x8000 | d << 8 | sysm) for sysm in SPECIAL for d in (*range(13), 14)],
             "DSB, DMB, ISB": [(0xF3BF, 0x8F00 | kind << 4 | option) for kind in (4, 5, 6) for option in range(16)]}
    for name, codes in pairs.items():
        image = b''.join(struct.pack("<HH", *code) for code in codes)
        want = objdump(out, "decode32.bin", image)
        machine = Machine()
        machine.map_rom(0, image)
        wrong = [(f"{a:04x} {b:04x}", decoded(machine.cores[0], 4 * i), want[4 * i])
                 for i, (a, b) in enumerate(codes) if decoded(machine.cores[0], 4 * i) != want[4 * i]]
        group.check(not wrong, f"{name}: {len(wrong)} of {len(codes)} encodings differ, first {wrong[:3]}")
    return group


# ---- ALU ----------------------------------------------------------------------------------------------------
# Semantics as functions (a, b, c, v) -> (result, c, v): a = first operand, b = second operand, c and v = flags.
# ---- ALU의 동작을 함수 (a, b, c, v) -> (결과, c, v)로 나타낸다. a는 첫 피연산자, b는 두 번째 피연산자, c와 v는 플래그다.

VALUES = (0, 1, 2, 3, 0x1F, 0x20, 0x21, 0x7F, 0x80, 0xFF, 0x100, 0x120, 0x7FFF, 0x8000, 0xFFFF, 0x10000, 0x12345678,
          0x55555555, 0xAAAAAAAA, 0x7FFFFFFE, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFF80, 0xFFFF8000, 0xFFFFFFFE, M)


def signed(x):
    return x - 2 ** 32 if x >= 2 ** 31 else x


def add_with_carry(x, y, carry):
    unsigned_sum, signed_sum = x + y + carry, signed(x) + signed(y) + carry
    result = unsigned_sum % 2 ** 32
    return result, int(result != unsigned_sum), int(signed(result) != signed_sum)


def shift(step, amount):
    def apply(a, b, c, v):
        for _ in range(amount(b)):
            a, c = step(a)
        return a, c, v
    return apply


def lsl(x):
    return x * 2 % 2 ** 32, x // 2 ** 31          # (value, bit that falls out)
                                                  # (값, 밀려 나가는 비트)


def lsr(x):
    return x // 2, x % 2


def asr(x):
    return x // 2 + (2 ** 31 if x >= 2 ** 31 else 0), x % 2


def ror(x):
    return x // 2 + x % 2 * 2 ** 31, x % 2


def adder(operands):
    return lambda a, b, c, v: add_with_carry(*operands(a, b, c))


def logic(function):
    return lambda a, b, c, v: (function(a, b) % 2 ** 32, c, v)


def by_register(b):
    return b % 256


def bytes_of(x):
    return x.to_bytes(4, 'little')


def number(data, sign=False, order='little'):
    return int.from_bytes(data, order, signed=sign) % 2 ** 32


ALU = (('ands', logic(lambda a, b: a & b)), ('eors', logic(lambda a, b: a ^ b)), ('lsls', shift(lsl, by_register)),
       ('lsrs', shift(lsr, by_register)), ('asrs', shift(asr, by_register)), ('adcs', adder(lambda a, b, c: (a, b, c))),
       ('sbcs', adder(lambda a, b, c: (a, M - b, c))), ('rors', shift(ror, by_register)), ('tst', logic(lambda a, b: a & b)),
       ('rsbs', adder(lambda a, b, c: (M - b, 0, 1))), ('cmp', adder(lambda a, b, c: (a, M - b, 1))),
       ('cmn', adder(lambda a, b, c: (a, b, 0))), ('orrs', logic(lambda a, b: a | b)), ('muls', logic(lambda a, b: a * b)),
       ('bics', logic(lambda a, b: a & (M - b))), ('mvns', logic(lambda a, b: M - b)))
PLAIN = ((0xB200, 'sxth', lambda x: number(bytes_of(x)[:2], True)), (0xB240, 'sxtb', lambda x: number(bytes_of(x)[:1], True)),
         (0xB280, 'uxth', lambda x: number(bytes_of(x)[:2])), (0xB2C0, 'uxtb', lambda x: number(bytes_of(x)[:1])),
         (0xBA00, 'rev', lambda x: number(bytes_of(x), order='big')),
         (0xBA40, 'rev16', lambda x: number(bytes_of(x)[:2], order='big') + (number(bytes_of(x)[2:], order='big') << 16)),
         (0xBAC0, 'revsh', lambda x: number(bytes_of(x)[:2], True, 'big')))


def alu_cases():
    """(name, encoding, d, n, m, semantics, sets flags): result to register d (None: compare only), operand a from
    register n, operand b from register m."""
    for d, m in ((1, 2), (1, 1)):                         # different registers, and the same one twice
                                                          # 서로 다른 레지스터를 쓰는 경우와 같은 레지스터를 두 번 쓰는 경우
        for i, (name, semantics) in enumerate(ALU):
            result = None if name in ('tst', 'cmp', 'cmn') else d
            yield f"{name} r{d}, r{m}", 0x4000 | i << 6 | m << 3 | d, result, d, m, semantics, True
        yield f"adds r3, r{d}, r{m}", 0x1803 | m << 6 | d << 3, 3, d, m, adder(lambda a, b, c: (a, b, 0)), True
        yield f"subs r{d}, r{d}, r{m}", 0x1A00 | m << 6 | d << 3 | d, d, d, m, adder(lambda a, b, c: (a, M - b, 1)), True
        yield f"add r{d}, r{m}", 0x4400 | m << 3 | d, d, d, m, logic(lambda a, b: a + b), False
        for code, name, function in PLAIN:
            yield f"{name} r{d}, r{m}", code | m << 3 | d, d, d, m, logic(lambda a, b, f=function: f(b)), False
    yield "cmp r9, r12", 0x45E1, None, 9, 12, adder(lambda a, b, c: (a, M - b, 1)), True
    yield "add r9, r12", 0x44E1, 9, 9, 12, logic(lambda a, b: a + b), False
    yield "mov r9, r12", 0x46E1, 9, 9, 12, logic(lambda a, b: b), False
    for imm in range(32):
        for i, (name, step) in enumerate((("lsls", lsl), ("lsrs", lsr), ("asrs", asr))):
            count = imm if i == 0 else imm or 32
            yield f"{name} r1, r2, #{count}", i << 11 | imm << 6 | 2 << 3 | 1, 1, 2, 2, shift(step, lambda b, n=count: n), True
    for imm in range(8):
        yield f"adds r1, r2, #{imm}", 0x1C00 | imm << 6 | 2 << 3 | 1, 1, 2, 2, adder(lambda a, b, c, i=imm: (a, i, 0)), True
        yield f"subs r1, r2, #{imm}", 0x1E00 | imm << 6 | 2 << 3 | 1, 1, 2, 2, adder(lambda a, b, c, i=imm: (a, M - i, 1)), True
    for imm in (0, 1, 2, 0x7F, 0x80, 0xFE, 0xFF):
        yield f"movs r1, #{imm}", 0x2100 | imm, 1, 1, 1, logic(lambda a, b, i=imm: i), True
        yield f"cmp r1, #{imm}", 0x2900 | imm, None, 1, 1, adder(lambda a, b, c, i=imm: (a, M - i, 1)), True
        yield f"adds r1, #{imm}", 0x3100 | imm, 1, 1, 1, adder(lambda a, b, c, i=imm: (a, i, 0)), True
        yield f"subs r1, #{imm}", 0x3900 | imm, 1, 1, 1, adder(lambda a, b, c, i=imm: (a, M - i, 1)), True


def test_alu(out):
    group = harness.Group("ALU vs manual pseudo-code")
    cases = list(alu_cases())
    machine = Machine()
    machine.map_rom(0, struct.pack(f"<{len(cases)}H", *(case[1] for case in cases)))
    cpu, runs = machine.cores[0], 0
    for i, (name, _, d, n, m, semantics, sets_flags) in enumerate(cases):
        wrong = []
        for a in VALUES:
            for b in VALUES if m != n else (a,):
                for flags in range(16):
                    if m != n and flags not in (0b0110, 0b1001, 0b0101, 0b1010):       # C and V in all combinations
                        # C와 V의 모든 조합
                        continue
                    before = [flags >> 3 & 1, flags >> 2 & 1, flags >> 1 & 1, flags & 1]
                    regs = [0x5A5A0000 + 4 * j for j in range(14)] + [M, 2 * i]
                    regs[n], regs[m] = a, b
                    cpu.regs[:], cpu.flags[:] = regs, before
                    result, c, v = semantics(a, b, before[2], before[3])
                    if d is not None:
                        regs[d] = result
                    regs[15] += 2
                    after = [int(result >= 2 ** 31), int(result == 0), c, v] if sets_flags else before
                    cpu.tick()
                    runs += 1
                    if cpu.regs != regs or cpu.flags != after:
                        wrong.append(f"a = {a:#x}, b = {b:#x}, NZCV = {before}: got {[hex(r) for r in cpu.regs[:4]]} "
                                     f"{[int(f) for f in cpu.flags]}, expected {[hex(r) for r in regs[:4]]} {after}")
        group.check(not wrong, f"{name}: {len(wrong)} results differ, first {wrong[:1]}")
    group.note(f"{len(cases)} instructions, {runs} operand and flag combinations")
    return group


# ---- timing ---------------------------------------------------------------------------------------------------
# instruction: cycles of the Cortex-M0, cycles of the Cortex-M0+ (zero wait states, fast multiplier).
# When it is executed Z is set, r0 = 0x101, r1 and sp point to RAM that is filled with 0x101; the event register
# is set and a masked interrupt is pending, so WFE and WFI do not wait.
# ---- 명령마다 Cortex-M0와 Cortex-M0+의 사이클 수를 둔다(대기 상태 0, 빠른 곱셈기). 실행할 때 Z가 설정돼 있고 r0 = 0x101이며 r1과
# sp는 0x101로 채운 RAM을 가리킨다. 이벤트 레지스터가 설정돼 있고 마스킹된 인터럽트가 대기 중이라 WFE와 WFI가 기다리지 않는다.
TIMING = """
movs r2, #1: 1 1            |  movs r2, r3: 1 1          |  mov r8, r3: 1 1           |  mov pc, r0: 3 2
adds r2, r3, r4: 1 1        |  adds r2, #1: 1 1          |  add r2, r8: 1 1           |  add pc, r0: 3 2
add sp, #8: 1 1             |  add r2, sp, #4: 1 1       |  subs r2, r3, #1: 1 1      |  sbcs r2, r3: 1 1
rsbs r2, r3, #0: 1 1        |  muls r2, r3, r2: 1 1      |  cmp r2, r3: 1 1           |  cmn r2, r3: 1 1
ands r2, r3: 1 1            |  mvns r2, r3: 1 1          |  lsls r2, r3, #5: 1 1      |  rors r2, r3: 1 1
ldr r2, [r1, #4]: 2 2       |  ldrh r2, [r1]: 2 2        |  ldrb r2, [r1]: 2 2        |  ldrsb r2, [r1, r5]: 2 2
ldr r2, [sp]: 2 2           |  .inst.n 0x4a00: 2 2       |  str r2, [r1, r5]: 2 2     |  strb r2, [r1]: 2 2
ldrh r2, [r1, r5]: 2 2      |  str r2, [sp, #4]: 2 2     |  strh r2, [r1, #6]: 2 2    |  wfi: 2 2
ldmia r1!, {r2, r3, r4}: 4 4 | stmia r1!, {r2}: 2 2      |  push {r2, r3}: 3 3        |  push {r2, r3, lr}: 4 4
pop {r2, r3}: 3 3           |  pop {pc}: 5 4             |  pop {r2, r3, pc}: 7 6     |  beq . + 6: 3 2
bne . + 6: 1 1              |  b . + 6: 3 2              |  bl . + 6: 4 3             |  bx r0: 3 2
blx r0: 3 2                 |  sxth r2, r3: 1 1          |  uxtb r2, r3: 1 1          |  rev r2, r3: 1 1
cpsid i: 1 1                |  mrs r2, apsr: 4 3         |  msr psp, r1: 4 3          |  wfe: 2 2
sev: 1 1                    |  .inst.n 0xbf00: 1 1       |  dmb: 4 3                  |  dsb: 4 3
isb: 4 3
"""


def test_timing(out):
    group = harness.Group("instruction timing vs TRM")
    rows = [row.rsplit(':', 1) for row in re.split(r'[|\n]', TIMING) if row.strip()]
    lines = ["    .syntax unified", "    .cpu cortex-m0", "    .thumb", "    .word 0x20001000, 0x101"]
    for i, (code, _) in enumerate(rows):
        lines += [f"    .org {0x200 + 32 * i}, 0xBF", f"case_{i}: {code}"]
    lines = "\n".join(lines) + "\n    .org 0x2000, 0xBF\n"
    path = harness.assemble(out, "timing", lines)
    for column, options in enumerate(({}, {'vtor': True})):
        machine, elf, _ = harness.machine_for(path, schedule='cycles', **options)
        for i, (code, cycles) in enumerate(rows):
            machine.reset()
            machine.write_bytes(0x20000800, struct.pack("<I", 0x101) * 0x400)
            cpu = machine.cores[0]
            cpu.regs[0], cpu.regs[1], cpu.regs[5], cpu.event, cpu.primask = 0x101, 0x20000900, 0, True, 1
            cpu.enabled |= 1 << 16
            cpu.set_pending(0)
            cpu.xpsr, cpu.pc = 0x41000000, elf.symbol(f"case_{i}")
            started = cpu.steps
            machine.step()
            count = 1
            while machine.step() and cpu.steps < started + 2:        # until the next instruction starts
                # 다음 명령이 시작될 때까지
                count += 1
            group.equal(count, int(cycles.split()[column]), f"{'M0+' if column else 'M0'}: {code.strip()}")
    return group


def run(out, quick):
    return [test_decoder(out), test_alu(out), test_timing(out)]

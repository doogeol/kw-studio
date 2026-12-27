#!/usr/bin/env python3
"""strtol(), strtoul(), atoi(), strrchr() and strnlen() of lib/libc and the heap of a program (kw/heap_impl.h) as Cortex-M3
and Cortex-M0 code on scripts/kwemu, where a long has 32 bits: against a reference in Python.

  test_libc_m0.py [--out DIR]

tests/lib/libc runs the same sources on the host, where a long may have 64 bits. Prints the bytes of every function and
compares them with LIMITS. Planted defects have to be found.

Exit status: 0 good, 1 bad, 77 no arm-none-eabi-gcc."""
import argparse
import os
import random
import re
import resource
import shutil
import signal
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
from kwemu import EmuError, Machine                                             # noqa: E402

ARM_CC = 'arm-none-eabi-gcc'
CFLAGS = ('-mthumb -Os -ffreestanding -ffunction-sections -fdata-sections -std=c11 -Wall -Wextra -Werror -Wshadow '
          '-Wstrict-prototypes').split()
RAM, TEXT = 0x20000000, 0x20002000
HEAP_BYTES = 512
PROGRAM = f'''#define KW_HEAP_BYTES {HEAP_BYTES}
#include <kw/heap_impl.h>
void *const keep[] = {{ (void *)strtol, (void *)strtoul, (void *)atoi, (void *)strrchr, (void *)strnlen, (void *)malloc,
                        (void *)free, (void *)calloc, (void *)realloc, kw_heap_w }};
'''
SOURCES = {'string.c': 'lib/libc/string.c', 'stdlib.c': 'lib/libc/stdlib.c', 'heap_impl.h': 'include/kw/heap_impl.h'}
# Bytes of code at most, on a Cortex-M0 and a Cortex-M3. digit() and number() count for the conversions together.
# Cortex-M0와 Cortex-M3의 최대 코드 바이트 수다. 변환에서는 digit()과 number()를 함께 센다.
LIMITS = {'conversions': 310, 'strrchr': 24, 'strnlen': 20, 'malloc': 132, 'free': 16, 'calloc': 52, 'realloc': 60}
LIMITS_M3 = {'conversions': 300, 'strrchr': 24, 'strnlen': 20, 'malloc': 120, 'free': 16, 'calloc': 44, 'realloc': 52}

# Planted defects: (what is wrong, file, text, text in its place).
# 심어 둔 결함은 (잘못된 점, 파일, 원문, 대체문) 순이다.
DEFECTS = (
    ('an overflow of the upper half is forgotten', 'stdlib.c', 'if (high >> HALF)', 'if (high >> HALF > 1u)'),
('LONG_MAX is off by one', 'stdlib.c', 'v > (unsigned long)LONG_MAX)', 'v > (unsigned long)LONG_MAX + 1u)'),
    ('"0x" without a digit behind it is skipped', 'stdlib.c', ' && digit(p[2]) < 16u', ''),
    ('a base above 36 is taken', 'stdlib.c', '<= 34u', '<= 35u'),
    ('strrchr() does not look at the 0 at the end', 'string.c', '} while (*s++);', '} while (*++s);'),
    ('strnlen() reads one character too many', 'string.c', 'while (i < n && s[i])', 'while (s[i] && i < n)'),
    ('neighbours that are free stay apart', 'heap_impl.h', '*b += *next; ', 'break; '),
    ('the rest of a split block is lost', 'heap_impl.h', 'b[need / 4u] = *b - need;', 'b[need / 4u] = 9u;'),
    ('realloc() copies too little', 'heap_impl.h', '& ~1u) - 4u;', '& ~1u) - 8u;'),
    ('the size of a block wraps', 'heap_impl.h', 'if (n < KW_HEAP_BYTES)', 'if (n + 11u < KW_HEAP_BYTES)'),
)


def must(command):
    with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True) as child:
        try:
            text, _ = child.communicate(timeout=120)
        except subprocess.TimeoutExpired:
            os.killpg(child.pid, signal.SIGKILL)        # the compiler has children
                                                        # 컴파일러에 자식 프로세스가 있다.
            raise
    if child.returncode:
        raise SystemExit(' '.join(command) + '\n' + text)
    return text


def build(out, defect=None, cpu='cortex-m0'):
    """The sources, with a defect or as they are -> the ELF file"""
    os.makedirs(os.path.join(out, 'kw'), exist_ok=True)
    for name, path in SOURCES.items():
        with open(os.path.join(ROOT, path), encoding='utf-8') as f:
            text = f.read()
        if defect and defect[1] == name:
            assert text.count(defect[2]) == 1, f'{path} has no single place for the defect "{defect[0]}"'
            text = text.replace(defect[2], defect[3])
        with open(os.path.join(out, 'kw' if name.endswith('.h') else '', name), 'w', encoding='utf-8') as f:
            f.write(text)
    with open(os.path.join(out, 'program.c'), 'w', encoding='utf-8') as f:
        f.write(PROGRAM)
    with open(os.path.join(ROOT, 'lib', 'libc', 'CMakeLists.txt'), encoding='utf-8') as f:
        options = re.findall(r'-f[\w-]+', re.sub(r'#.*', '', f.read()))
    elf = os.path.join(out, 'libc_m0.elf')
    must([ARM_CC, '-mcpu=' + cpu, *CFLAGS, *options, '-DKW_CPU_KIND=1', '-nostdlib', '-I' + out,
          *('-I' + os.path.join(ROOT, d) for d in ('lib/libc/include', 'include')),
          '-Wl,-Ttext=0,-Tdata=0x20001000,-Tbss=0x20001100,-e,strtol,--gc-sections,-u,keep',
          *(os.path.join(out, n) for n in ('program.c', 'string.c', 'stdlib.c')), '-lgcc', '-o', elf])
    return elf


def sizes(elf):
    """Bytes of the functions that LIMITS names"""
    all_of = {s[3]: int(s[1], 16) for s in map(str.split, must(['arm-none-eabi-nm', '-S', elf]).splitlines()) if len(s) == 4}
    out = {n: all_of[n] for n in LIMITS if n != 'conversions'}
    out['conversions'] = sum(all_of.get(n, 0) for n in ('strtol', 'strtoul', 'atoi', 'number', 'digit'))
    return out


def reference(text, base):
    """What the C standard says for a 32-bit long -> (value without a limit, characters used), None: no number"""
    m = re.match(rb'[ \t\n\v\f\r]*([+-]?)', text)
    at, sign = m.end(), -1 if m[1] == b'-' else 1
    if base in (0, 16) and re.match(rb'0[xX][0-9a-fA-F]', text[at:]):
        at, base = at + 2, 16
    elif base == 0:
        base = 8 if text[at:at + 1] == b'0' else 10
    digits = b'0123456789abcdefghijklmnopqrstuvwxyz'[:base]
    n = 0
    while text[at + n:at + n + 1] and text[at + n:at + n + 1].lower() in digits:
        n += 1
    return (sign * int(text[at:at + n], base), at + n) if n else (0, 0)


class Code:
    def __init__(self, elf, cpu):
        self.machine = Machine(schedule='cycles', cpu=cpu)
        self.machine.map_rom(0, 0x4000)
        self.machine.map_ram(RAM, 0x4000)
        self.elf, self.core = self.machine.load_elf(elf), self.machine.cores[0]
        self.core.sp = RAM + 0x4000
        self.heap = self.elf.symbol('kw_heap_w')

    def call(self, name, *args):
        return self.core.call(self.elf.symbol(name), *(a & 0xFFFFFFFF for a in args), max_steps=200000)

    def word(self, addr):
        return int.from_bytes(self.machine.read_bytes(addr, 4), 'little')


def texts(rand):
    yield from (b'', b'0', b'-0', b'0x', b'0xg', b'-0x', b' \t\n\v\f\r-12z', b'+-1', b'\x081', b'08', b'0b1', b'\xff1', b'1\xff')
    for edge in (2 ** 31, 2 ** 32, 2 ** 33, 2 ** 48):
        for value in range(edge - 2, edge + 3):
            for sign in ('', '-', '+'):
                yield from (f'{sign}{value}'.encode(), f'{sign}0x{value:X}'.encode(), f'{sign}0{value:o}'.encode())
    for _ in range(1500):
        n = rand.randrange(14)
        yield bytes(rand.choice(b'0123456789abcdefxXzZ +-' if i < 3 else b'0123456789afFzZ') for i in range(n))


def conversions(code):
    rand, count = random.Random(1), 0
    end_at = RAM + 0x1800
    for text in texts(rand):
        code.machine.write_bytes(TEXT, text + b'\0')
        for base in (0, 10, 16, rand.randrange(2, 37)):
            value, used = reference(text, base)
            want = min(max(value, -2 ** 31), 2 ** 31 - 1) & 0xFFFFFFFF
            unsigned = value & 0xFFFFFFFF if abs(value) < 2 ** 32 else 0xFFFFFFFF
            for name, result in (('strtol', want), ('strtoul', unsigned)):
                got = code.call(name, TEXT, end_at, base)
                count += 1
                if (got, code.word(end_at) - TEXT) != (result, used):
                    yield f'{name}({text}, {base}): {got:#x}, {code.word(end_at) - TEXT} characters; expected {result:#x}, {used}'
        if code.call('atoi', TEXT) != min(max(reference(text, 10)[0], -2 ** 31), 2 ** 31 - 1) & 0xFFFFFFFF:
            yield f'atoi({text})'
    code.machine.write_bytes(TEXT, b'10\0')
    for base in (1, 37, -1, 2 ** 31):
        if (code.call('strtoul', TEXT, end_at, base), code.word(end_at)) != (0, TEXT):
            yield f'base {base} is taken'
    print(f'  {count} conversions')


def strings(code):
    text = b'abcabc\xe1z'
    top = RAM + 0x4000                                          # behind the memory: an access there faults
                                                                # 메모리 뒤쪽이라 접근하면 결함이 발생한다.
    code.machine.write_bytes(top - 9, text + b'\0')
    sp, code.core.sp = code.core.sp, RAM + 0x3000
    for c in (*text, 0, ord('q'), 0x161, -31):
        at = (text + b'\0').rfind(c & 0xFF)
        want = 0 if at < 0 else top - 9 + at
        if code.call('strrchr', top - 9, c) != want:
            yield f'strrchr(text, {c})'
    for n in (*range(12), 0xFFFFFFFF):
        if code.call('strnlen', top - 9, n) != min(n, 8):
            yield f'strnlen(text, {n})'
    code.machine.write_bytes(top - 4, b'xxxx')                  # no 0 before the end of the memory
                                                                # 메모리가 끝나기 전에 0이 없다.
    for n in range(5):
        if code.call('strnlen', top - 4, n) != n:
            yield f'strnlen(4 characters without an end, {n})'
    code.core.sp = sp


def heap(code):
    rand, blocks = random.Random(2), {}
    largest, whole = HEAP_BYTES - 12, code.heap + 8

    def all_free():
        p = code.call('malloc', largest)
        code.call('free', p)
        return p == whole

    if not all_free():
        yield 'the whole heap is not one block'
    for n in (largest + 1, HEAP_BYTES, 2 ** 32 - 1, 2 ** 32 - 4, 2 ** 32 - 11, 2 ** 32 - 12):
        if code.call('malloc', n) != 0:
            yield f'malloc({n:#x}) does not fail'
    for n, size in ((2 ** 16, 2 ** 16), (2 ** 32 - 1, 2), (HEAP_BYTES, HEAP_BYTES), (1, largest + 1)):
        if code.call('calloc', n, size) != 0:
            yield f'calloc({n:#x}, {size:#x}) succeeds'
    for step in range(3000):
        slot, n = rand.randrange(12), rand.randrange(70)
        p, data = blocks.pop(slot, (0, b''))
        if p and code.machine.read_bytes(p, len(data)) != data:
            yield f'step {step}: a block has lost its contents'
        if p and rand.random() < 0.45:
            code.call('free', p)
            continue
        zeroed = not p and rand.random() < 0.3
        new = code.call('calloc', n, 1) if zeroed else code.call('realloc', p, n)
        if not new:
            if p:
                blocks[slot] = p, data
            continue
        kept = bytes(n) if zeroed else data[:n]
        if bytes(code.machine.read_bytes(new, len(kept))) != kept:
            yield f'step {step}: a new block has the wrong contents'
        if new % 8 or not whole <= new <= code.heap + HEAP_BYTES - 4 - n or \
                any(new < q + len(d) and q < new + n for q, d in blocks.values()):
            yield f'step {step}: a block at {new - code.heap} lies over another one or outside of the heap'
        data = rand.randbytes(n)
        code.machine.write_bytes(new, data)
        blocks[slot] = new, data
    for p, _ in blocks.values():
        code.call('free', p)
    code.call('free', 0)
    if not all_free():
        yield 'the heap is not whole again'


def failures(elf, cpu, parts=(conversions, strings, heap)):
    """The first findings as text; a fault of the code is one, too."""
    out = []
    for part in parts:
        try:
            for finding in part(Code(elf, cpu)):
                out.append(finding)
                if len(out) > 5:
                    break
        except EmuError as e:
            out.append(f'{part.__name__}: {e}')
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--out', help='directory for the files that are built; default: a temporary one')
    a = p.parse_args()
    if not shutil.which(ARM_CC):
        print('no ' + ARM_CC)
        return 77
    resource.setrlimit(resource.RLIMIT_CPU, (60, 60))           # seconds; a run needs 8. A planted defect may loop
                                                                # 초 단위다. 한 번 실행에 8초가 걸린다. 심어 둔 결함으로 무한
                                                                # 반복할 수 있다.
    with tempfile.TemporaryDirectory(prefix='kwlibc-') as temporary:
        out = a.out or temporary
        bad = []
        for cpu, limits in (('cortex-m3', LIMITS_M3), ('cortex-m0', LIMITS)):
            elf = build(os.path.join(out, cpu), cpu=cpu)
            bad += [f'{cpu}: {finding}' for finding in failures(elf, cpu)]
            have = sizes(elf)
            print(f'  bytes on a {cpu}: ' + ', '.join(f'{n} {have[n]}' for n in limits))
            bad += [f'{cpu}: {n}: {have[n]} bytes, limit {limits[n]}' for n in limits if have[n] > limits[n]]
        for defect in DEFECTS:
            part = heap if defect[1] == 'heap_impl.h' else strings if defect[1] == 'string.c' else conversions
            found = failures(build(os.path.join(out, 'defect'), defect), 'cortex-m0', (part,))
            print(f'  planted: {defect[0]}: ' + (found[0].split('\n')[0] if found else 'NOT FOUND'))
            if not found:
                bad.append('planted defect not found: ' + defect[0])
    print('\n'.join(bad) + '\nFAILED' if bad else 'ok')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())

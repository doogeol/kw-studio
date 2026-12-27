#!/usr/bin/env python3
"""memcpy(), memmove() and memset() of lib/libc/string.c against a reference that works byte by byte (Python's slices),
and their price in cycles.

  test_string.py --on m3 | m0 | host [--out DIR]

Every length to 80 with every pair of places inside a word, every overlap in both directions, and the bytes around the
target: none may change.
  m0    the Cortex-M0 machine code, built with the options of lib/libc/CMakeLists.txt, on scripts/kwemu. An access across
        a word border faults there as it does on the chip. Prints the cycles of a call and compares them with LIMITS.
  m3    the same as Cortex-M3 code. That CPU could do such an access; the test makes it a fault (CCR.UNALIGN_TRP), because
        the functions also work on devices and on memory where it is one.
  host  the same source for this computer in a shared library, where such an access ends the program (sanitizer trap).
Both run two planted defects as well, which the comparison has to find.

Exit status: 0 good, 1 bad, 77 a compiler is missing."""
import argparse
import ctypes
import functools
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
from kwemu import EmuError, Machine                                             # noqa: E402

ARM_CC = 'arm-none-eabi-gcc'
LIBC = os.path.join(ROOT, 'lib', 'libc')
KW_INCLUDE = os.path.join(ROOT, 'include')         # string.c names its exports with kw/kw_export.h
                                                   # string.c는 kw/kw_export.h로 내보낼 항목을 지정한다.
WARN = '-std=c11 -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes'.split()
FUNCTIONS = ('memcpy', 'memmove', 'memset')
LONGEST = 80
SIZE = 512                                      # bytes of the memory that a call works in
                                                # 호출 한 번이 사용하는 메모리의 바이트 수
MIDDLE = 256

# Cycles of one call, first to last instruction of the function, memory without wait states, for these numbers of bytes:
# what the loops of single bytes took on a Cortex-M0, and what a change of string.c may take at most.
# 지정한 바이트 수마다 함수의 첫 명령부터 마지막 명령까지 호출 한 번의 사이클 수다. 메모리 대기 상태는 없다. Cortex-M0에서 한
# 바이트씩 처리하는 루프의 측정값과 string.c를 변경한 뒤 허용할 최댓값을 둔다.
LENGTHS = (1, 4, 16, 64, 512)
BYTE_LOOPS = {
    'memcpy, aligned':          (24, 60, 204, 780, 6156),
    'memcpy, places 0 and 1':   (24, 60, 204, 780, 6156),
    'memmove, up by 4':         (26, 50, 146, 530, 4114),
    'memmove, down by 4':       (26, 53, 161, 593, 4625),
    'memmove, down by 1':       (26, 53, 161, 593, 4625),
    'memmove, no overlap':      (26, 50, 146, 530, 4114),
    'memset, aligned':          (17, 47, 167, 647, 5127),
    'memset, place 1':          (17, 47, 167, 647, 5127),
}
LIMITS_M0 = {
    'memcpy, aligned':          (18, 36, 74, 180, 1200),
    'memcpy, places 0 and 1':   (18, 50, 150, 540, 4200),
    'memmove, up by 4':         (26, 45, 75, 185, 1200),
    'memmove, down by 4':       (26, 45, 65, 175, 1190),
    'memmove, no overlap':      (26, 45, 75, 185, 1200),
    'memmove, down by 1':       (26, 64, 190, 680, 5200),
    'memset, aligned':          (17, 36, 65, 145, 940),
    'memset, place 1':          (17, 54, 75, 165, 960),
}
LIMITS_M3 = {
    'memcpy, aligned':          (17, 33, 61, 171, 1200),
    'memcpy, places 0 and 1':   (17, 46, 144, 536, 4192),
    'memmove, up by 4':         (20, 36, 64, 174, 1202),
    'memmove, down by 4':       (20, 36, 56, 166, 1194),
    'memmove, no overlap':      (20, 36, 64, 174, 1202),
    'memmove, down by 1':       (20, 52, 150, 542, 4198),
    'memset, aligned':          (16, 31, 53, 138, 938),
    'memset, place 1':          (16, 50, 72, 158, 957),
}
LIMITS = {'m0': LIMITS_M0, 'm3': LIMITS_M3}
CPUS = {'m0': 'cortex-m0', 'm3': 'cortex-m3'}
CALLS = {                                       # target, source or value: offsets in the memory of the calls
                                                # 목적지와 원본은 호출용 메모리 안의 오프셋이다. 원본 대신 값이 올 수도 있다.
    'memcpy, aligned':          ('memcpy', 0, 2048),
    'memcpy, places 0 and 1':   ('memcpy', 0, 2049),
    'memmove, up by 4':         ('memmove', 4, 0),
    'memmove, down by 4':       ('memmove', 0, 4),
    'memmove, down by 1':       ('memmove', 0, 1),
    'memmove, no overlap':      ('memmove', 0, 2048),
    'memset, aligned':          ('memset', 0, None),
    'memset, place 1':          ('memset', 1, None),
}

# Planted defects: (what is wrong, text of string.c, text in its place).
# 심어 둔 결함은 (잘못된 점, string.c 원문, 대체문) 순이다.
DEFECTS = (
    ('memmove() copies every overlap from the end', '(uintptr_t)q - (uintptr_t)p >= n', 'n + 1 != 0'),
    ('words are moved to and from any address', 'n >= 4 && !unaligned((uintptr_t)d ^ (uintptr_t)s)', 'n >= 4'),
)


def must(command):
    result = subprocess.run(command, capture_output=True, text=True, timeout=120)
    if result.returncode:
        raise SystemExit(' '.join(command) + '\n' + result.stderr + result.stdout)
    return result.stdout


def source_of(out, name, defect):
    """string.c in a file of its own, with a defect or as it is."""
    with open(os.path.join(LIBC, 'string.c'), encoding='utf-8') as f:
        text = f.read()
    if defect:
        assert text.count(defect[1]) == 1, f'string.c has no single place for the defect "{defect[0]}"'
        text = text.replace(defect[1], defect[2])
    path = os.path.join(out, name + '.c')
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text)
    return path


class Arm:
    """The functions as code of a Cortex-M. Memory of the calls: SIZE bytes, seen as offsets."""
    BASE = 0x20000000
    UNALIGN_TRP = 8                             # in the register CCR of a Cortex-M3
                                                # Cortex-M3의 CCR 레지스터 안

    def __init__(self, cpu, out, name, defect=None):
        with open(os.path.join(LIBC, 'CMakeLists.txt'), encoding='utf-8') as f:
            options = re.findall(r'-f[\w-]+', re.sub(r'#.*', '', f.read()))
        elf = os.path.join(out, name + '.elf')
        must([ARM_CC, '-mcpu=' + cpu, '-mthumb', '-Os', '-ffreestanding', '-ffunction-sections', '-nostdlib', *WARN,
              *options, '-I' + os.path.join(LIBC, 'include'), '-I' + KW_INCLUDE, '-Wl,-Ttext=0,-e,memcpy', source_of(out, name, defect), '-o', elf])
        self.machine = Machine(schedule='cycles', cpu=cpu)
        self.machine.map_rom(0, 0x1000)
        self.machine.map_ram(self.BASE, 0x4000)
        self.elf, self.core = self.machine.load_elf(elf), self.machine.cores[0]
        self.core.sp = self.BASE + 0x4000
        if cpu == 'cortex-m3':
            self.core.ccr |= self.UNALIGN_TRP
        sizes = (line.split() for line in must(['arm-none-eabi-nm', '-S', elf]).splitlines())
        self.sizes = {s[3]: int(s[1], 16) for s in sizes if len(s) == 4 and s[3] in FUNCTIONS}

    def write(self, data):
        self.machine.write_bytes(self.BASE, data)

    def read(self):
        return bytes(self.machine.read_bytes(self.BASE, SIZE))

    def call(self, function, target, other, n):
        """Returns the result as an offset, or None if the code faulted."""
        try:
            return self.core.call(self.elf.symbol(function), self.BASE + target,
                                  other if function == 'memset' else self.BASE + other, n) - self.BASE
        except EmuError:
            return None

    def cycles(self, function, target, other, n):
        before = self.core.cycles
        self.call(function, target, other, n)
        return self.core.cycles - before


class Host:
    """The functions as code of this computer."""

    def __init__(self, out, name, defect=None):
        library = os.path.join(out, name + '.so')
        with open(os.path.join(LIBC, 'include', 'string.h'), encoding='utf-8') as f:
            names = re.findall(r'^\S.*?(\w+)\(.*\);$', f.read(), re.M)           # none may meet the C library's
                # 어느 것도 C 라이브러리의 것과 겹치면 안 된다.
        must([host_cc(), '-shared', '-fPIC', '-O1', '-fno-builtin', '-ffreestanding', *WARN, '-I' + os.path.join(LIBC, 'include'), '-I' + KW_INCLUDE,
              '-fsanitize=undefined', '-fsanitize-undefined-trap-on-error',
              *(f'-D{f}=kw_test_{f}' for f in names), source_of(out, name, defect), '-o', library])
        self.library = ctypes.CDLL(library)
        self.memory = ctypes.create_string_buffer(SIZE + 16)
        self.base = ctypes.addressof(self.memory) + 15 & ~15
        for f in FUNCTIONS:
            function = getattr(self.library, 'kw_test_' + f)
            function.restype = ctypes.c_void_p
            function.argtypes = [ctypes.c_void_p, ctypes.c_int if f == 'memset' else ctypes.c_void_p, ctypes.c_size_t]

    def write(self, data):
        ctypes.memmove(self.base, data, len(data))

    def read(self):
        return ctypes.string_at(self.base, SIZE)

    def call(self, function, target, other, n):
        return getattr(self.library, 'kw_test_' + function)(
            self.base + target, other if function == 'memset' else self.base + other, n) - self.base


def host_cc():
    return next((c for c in (os.environ.get('CC'), 'cc', 'gcc', 'clang') if c and shutil.which(c)), None)


def cases():
    """(function, target, source or value, length)."""
    for n in range(LONGEST + 1):
        for to in range(4):
            for source in range(4):
                yield 'memcpy', MIDDLE + to, 64 + source, n
            for value in (0, 0xA5, 0x17F, -2):
                yield 'memset', MIDDLE + to, value, n
            for distance in range(-n - 1, n + 2):                               # every overlap, and just none
                # 모든 중첩과 경계에서 막 겹치지 않는 경우
                yield 'memmove', MIDDLE + to, MIDDLE + to + distance, n


def compare(code, stop_at_first=False):
    """(calls, failures as text)."""
    fresh = bytes((i * 167 + (i >> 8) * 13 + 5) & 0xFF for i in range(SIZE))    # neighbours differ, 256 values
        # 이웃한 값이 서로 다른 256가지 값
    count, bad = 0, []
    for function, target, other, n in cases():
        want = bytearray(fresh)
        want[target:target + n] = bytes([other & 0xFF]) * n if function == 'memset' else fresh[other:other + n]
        code.write(fresh)
        result = code.call(function, target, other, n)
        count += 1
        if result != target or code.read() != want:
            bad.append(f'{function}(+{target}, {other}, {n}): ' + (
                'fault' if result is None else 'wrong result' if result != target else 'wrong bytes'))
            if stop_at_first:
                break
    return count, bad


def price(code, limits, before):
    print('bytes of code: ' + ', '.join(f'{f} {code.sizes[f]}' for f in FUNCTIONS))
    print(f'cycles {"":24}' + ''.join(f'{f"{n} B":>14}' for n in LENGTHS) + ('   (byte loops, now)' if before else ''))
    bad = []
    for name, (function, target, source) in CALLS.items():
        now = [code.cycles(function, target, 0 if source is None else source, n) for n in LENGTHS]
        texts = [f'{old} {new}' for old, new in zip(before[name], now)] if before else now
        print(f'  {name:29}' + ''.join(f'{text:>14}' for text in texts))
        bad += [f'{name}, {n} bytes: {c} cycles, limit {limit}' for n, c, limit in zip(LENGTHS, now, limits[name]) if c > limit]
    return bad


def finds(kind, number, out):
    """Whether the comparison sees planted defect <number>. In a process of its own, because on the host it may trap: the
    process ends with 3 or by a signal, and with something else if the test itself went wrong."""
    command = [sys.executable, '-B', os.path.abspath(__file__), '--on', kind, '--defect', str(number), '--out', out]
    code = subprocess.run(command, capture_output=True, timeout=300).returncode
    return code == 3 or code < 0


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--on', required=True, choices=(*CPUS, 'host'))
    p.add_argument('--out', help='directory for the files that are built; default: a temporary one')
    p.add_argument('--defect', type=int, choices=range(len(DEFECTS)), help=argparse.SUPPRESS)
    a = p.parse_args()
    if not (shutil.which(ARM_CC) if a.on in CPUS else host_cc()):
        print('no ' + (ARM_CC if a.on in CPUS else 'C compiler of the host'))
        return 77
    build = functools.partial(Arm, CPUS[a.on]) if a.on in CPUS else Host
    with tempfile.TemporaryDirectory(prefix='kwstring-') as temporary:
        out = a.out or temporary
        os.makedirs(out, exist_ok=True)
        if a.defect is not None:
            return 3 if compare(build(out, f'defect{a.defect}_{a.on}', DEFECTS[a.defect]), True)[1] else 0
        code = build(out, 'string_' + a.on)
        count, bad = compare(code)
        if a.on in CPUS:
            bad += price(code, LIMITS[a.on], BYTE_LOOPS if a.on == 'm0' else None)
        for number, defect in enumerate(DEFECTS):
            if not finds(a.on, number, out):
                bad.append('planted defect not found: ' + defect[0])
    print('\n'.join(bad[:20]) + ('\n' if bad else '') +
          f'{a.on}: {count} calls, {len(DEFECTS)} planted defects, {len(bad)} failures')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())

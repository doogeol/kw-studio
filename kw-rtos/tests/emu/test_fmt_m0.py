#!/usr/bin/env python3
"""kw_vfmt() (lib/utils/kw_fmt.c) as real Cortex-M3 and Cortex-M0 machine code on scripts/kwemu: its texts, and what it
costs.

  test_fmt_m0.py [--out DIR]

The host tests (tests/lib/fmt) cover the conversions. Here are the points where the target differs: 32-bit pointers and
arguments, 64-bit arguments at even word positions, on the Cortex-M0 the division of libgcc; and the limits of cycles
(zero wait states), stack, code size and calls of flush(), each a little above the value with GCC 13.3 (ratchet.py).

The negative controls put a wrong expectation into each of these checks: the test fails if one of them is not noticed.

Exit status: 0 good, 1 bad, 77 a compiler is missing."""
import argparse
import itertools
import os
import shutil
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path[:0] = [os.path.join(ROOT, 'scripts'), os.path.join(ROOT, 'tests', 'devicetree'), HERE]
import dt_run                                                                   # noqa: E402
import ratchet                                                                  # noqa: E402
from kwelf import Elf as KwElf                                                  # noqa: E402
from kwemu import Machine, devices                                              # noqa: E402

ARM_CC = 'arm-none-eabi-gcc'
CFLAGS = ('-mthumb -Os -std=c11 -ffreestanding -ffunction-sections -fdata-sections -nostdlib '
          '-Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wundef').split()
RAM, SP, OUT, FMT, ARGS, STRINGS, BUFFER = (0x20000000 + n for n in (0, 0x20000, 0x30000, 0x30100, 0x30200, 0x30300, 0x31000))
CAP = 32                                        # the buffer of printf() and of kw_shell_printf()
                                                # printf()와 kw_shell_printf()의 버퍼
PORT = 0x40002000                               # as in fmt/fmt_m0.c
                                                # fmt/fmt_m0.c와 같다.
MAX_STEPS = 200_000



class AtTheEnd(bytes):
    """A string without a NUL whose last character is the last byte of RAM: reading on is a fault."""


# format, arguments (int: a word, bytes: a string, tuple: one 64-bit number), text; limits: cycles on a Cortex-M3 and on a
# Cortex-M0, calls of flush()
# 형식, 인수(int는 한 워드, bytes는 문자열, tuple은 64비트 수 하나), 텍스트 순이다. 한도는 Cortex-M3와 Cortex-M0의 사이클 수,
# flush() 호출 횟수다.
CASES = [
    ('%d', (12345,), '12345', (530, 660), 1),
    ('%d\n', (12345,), '12345\n', (610, 760), 1),
    ('%s %u %08x %s\n', (b'thread', 42, 0xBEEF, b'running'), 'thread 42 0000beef running\n', (1850, 2350), 1),
    ('[%d|%s|%5d|%-5u|%04x|%c|%%]\n', (3, b'y', -42, 7, 0xAB, ord('z')), '[3|y|  -42|7    |00ab|z|%]\n', (2830, 3600), 1),
    ('%-70s', (b'x',), 'x' + ' ' * 69, (1170, 1500), 3),
    ('%05d %.*s %p', (-42, 2, b'abc', 0x20001234), '-0042 ab 20001234', (1460, 1900), 1),
    ('%.3s|%.*s', (AtTheEnd(b'abc'), 2, AtTheEnd(b'bc')), 'abc|bc', (740, 900), 1),
    ('%d %q %d', (1, 2), '1 %q %d', (700, 880), 1),
    ('%d', (-2147483648,), '-2147483648', (790, 1000), 1),
]
CASES_LL = [
    ('%d %lld %u', (1, (-2 ** 63,), 7), '1 -9223372036854775808 7', (2370, 4700), 1),
    ('%llu %llX', ((2 ** 64 - 1,), (0x123456789ABCDEF0,)), '18446744073709551615 123456789ABCDEF0', (2660, 5200), 2),
    ('%d', (-5,), '-5', (380, 590), 1),
]
CPUS = ('cortex-m3', 'cortex-m0')               # in the order of the limits
                                                # 한도가 나오는 순서대로
LIMITS = {'cortex-m3': {0: {'bytes': 800, 'stack': 96}, 1: {'bytes': 930, 'stack': 104}},
          'cortex-m0': {0: {'bytes': 830, 'stack': 104}, 1: {'bytes': 1070, 'stack': 176}}}


# The functions above the formatter in the same file: test_print.py has their limits.
# 같은 파일에서 포매터를 호출하는 상위 함수들의 한도는 test_print.py에 있다.
ABOVE = ('kw_vsnprintf', 'kw_snprintf', 'kw_vprint', 'print_flush')


def build(out, cpu, wide):
    """Returns the ELF file and the bytes of code and constants of kw_fmt.c."""
    objects = []
    for source in ('tests/emu/crt/start.S', 'tests/emu/fmt/fmt_m0.c', 'lib/utils/kw_fmt.c'):
        objects.append(os.path.join(out, f'{os.path.basename(source)}.{wide}.o'))
        dt_run.must([ARM_CC, '-mcpu=' + cpu, *CFLAGS, '-DKW_CFG_FMT_LL=%d' % wide, '-I' + os.path.join(ROOT, 'include'),
                     '-c', os.path.join(ROOT, source), '-o', objects[-1]])
    elf = os.path.join(out, f'fmt_m0.{wide}.elf')
    dt_run.must([ARM_CC, '-mcpu=' + cpu, *CFLAGS, '-Wl,-T,' + os.path.join(ROOT, 'tests', 'emu', 'crt', 'link.ld'), *objects,
                 '-lgcc', '-o', elf])
    return elf, sum(section_sizes(objects[-1])) - sum(s.size for s in KwElf(objects[-1]).symbols if s.name in ABOVE)


def section_sizes(path):
    """Sizes of the allocated sections with contents of an ELF32 object file."""
    with open(path, 'rb') as f:
        data = f.read()
    offset, = struct.unpack_from('<I', data, 32)
    size, count = struct.unpack_from('<HH', data, 46)
    for i in range(count):
        _, kind, flags, _, _, length = struct.unpack_from('<6I', data, offset + i * size)
        if kind == 1 and flags & 2:             # SHT_PROGBITS, SHF_ALLOC
                                                # SHT_PROGBITS, SHF_ALLOC 속성
            yield length


class Formatter:
    def __init__(self, elf, cpu):
        self.machine = Machine(1, schedule='cycles', cpu=cpu)
        self.machine.map_rom(0, 0x40000)        # tests/emu/crt/link.ld
                                                # tests/emu/crt/link.ld 참조
        self.machine.map_ram(RAM, 0x40000, fill=0xA5)
        devices.Console(0x40000000).attach(self.machine)
        self.machine.map_mmio(PORT, 8, lambda addr, size, core: 0, self.port)
        self.pieces, self.address = [], 0
        self.elf = self.machine.load_elf(elf)
        self.machine.reset()
        if self.machine.run(MAX_STEPS) != 'exit':
            raise SystemExit('the start code does not end')

    def port(self, addr, size, value, core):
        """The two registers that take() writes: address, then length of a piece."""
        if addr == PORT:
            self.address = value
        else:
            self.pieces.append(self.machine.read_bytes(self.address, value))

    def run(self, fmt, args):
        """Returns the text, the result, cycles, bytes of stack and calls of take()."""
        m, cpu, symbol = self.machine, self.machine.cores[0], self.elf.symbol
        words, strings = [], STRINGS
        for arg in args:
            if isinstance(arg, tuple):          # AAPCS: 64 bits start at an even word
                                                # AAPCS에서는 64비트 값이 짝수 번째 워드에서 시작한다.
                words += [0xDEADBEEF] * (len(words) % 2)
                words += struct.unpack('<2I', struct.pack('<Q', arg[0] % 2 ** 64))
            elif isinstance(arg, AtTheEnd):
                m.write_bytes(RAM + 0x40000 - len(arg), arg)
                words.append(RAM + 0x40000 - len(arg))
            elif isinstance(arg, bytes):
                m.write_bytes(strings, arg + b'\0')
                words.append(strings)
                strings += len(arg) + 1
            else:
                words.append(arg % 2 ** 32)
        m.write_bytes(ARGS, struct.pack(f'<{len(words)}I', *words) + b'\xDD' * 16)
        m.write_bytes(FMT, fmt.encode() + b'\0')
        m.write_bytes(OUT, struct.pack('<IHHII', BUFFER, 0, CAP, symbol('take'), 0))
        m.write_bytes(BUFFER, b'\xA5' * (CAP + 16))
        m.write_bytes(SP - 1024, b'\xA5' * 1024)
        self.pieces = []
        start = cpu.cycles
        result = cpu.call(symbol('kw_vfmt'), OUT, FMT, ARGS, sp=SP, max_steps=MAX_STEPS)
        cycles = cpu.cycles - start
        stack = 1024 - next(i for i, b in enumerate(m.read_bytes(SP - 1024, 1024)) if b != 0xA5)
        text = b''.join(self.pieces).decode()
        if m.read_bytes(BUFFER + CAP, 16) != b'\xA5' * 16:
            text += ' and it wrote behind the buffer'
        return text, result, cycles, stack, len(self.pieces)


def judge(measured, expected):
    """What is wrong with one run; expected: text, most cycles or None, calls of flush(), most stack."""
    (text, result, cycles, stack, writes), (want, most, calls, room) = measured, expected
    wrong = []
    if (text, result) != (want, len(want)):
        wrong.append(f'{text!r}, result {result}, expected {want!r}')
    if most is not None and cycles > most:
        wrong.append(f'{cycles} cycles, limit {most}')
    if writes != calls:
        wrong.append(f'{writes} calls of flush(), expected {calls}')
    if stack > room:
        wrong.append(f'{stack} bytes of stack, limit {room}')
    return wrong


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--out', help='directory for the files that are built; default: a temporary one')
    a = p.parse_args()
    if not shutil.which(ARM_CC):
        print('no ' + ARM_CC)
        return 77
    bad = 0
    with tempfile.TemporaryDirectory(prefix='kwfmt-') as temporary:
        out = a.out or temporary
        os.makedirs(out, exist_ok=True)
        for (at, cpu), (wide, cases) in itertools.product(enumerate(CPUS), ((0, CASES), (1, CASES_LL))):
            limit, deepest = {k: ratchet.limit(n) for k, n in LIMITS[cpu][wide].items()}, 0
            folder = os.path.join(out, cpu)
            os.makedirs(folder, exist_ok=True)
            elf, size = build(folder, cpu, wide)
            formatter = Formatter(elf, cpu)
            for fmt, args, want, cycles, calls in cases:
                measured, most = formatter.run(fmt, args), ratchet.limit(cycles[at])
                deepest = max(deepest, measured[3])
                wrong = judge(measured, (want, most, calls, limit['stack']))
                print(f'{cpu}: {fmt!r}: {measured[2]} cycles' + ''.join(f'\n  FAIL {w}' for w in wrong))
                bad += len(wrong)
                for control in ((want + '!', most, calls, 1024), (want, measured[2] - 1, calls, 1024),
                                (want, None, calls + 1, 1024), (want, None, calls, measured[3] - 1)):
                    if not judge(measured, control):
                        print('  FAIL a negative control was not noticed')
                        bad += 1
            print(f'{cpu}, KW_CFG_FMT_LL={wide}: {size} bytes, limit {limit["bytes"]}; {deepest} bytes of stack with take(), '
                  f'limit {limit["stack"]}')
            bad += size > limit['bytes']
    print('FAILED' if bad else 'ok')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())

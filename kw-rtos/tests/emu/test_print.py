#!/usr/bin/env python3
"""kw_printf(), kw_snprintf() (lib/utils/kw_print.c, kw_fmt.c) as Cortex-M3 and Cortex-M0 machine code on scripts/kwemu: their
texts, and what they cost.

  test_print.py [--out DIR]

The serial class is a stand-in that takes a piece in a few cycles (print/print.c), and so is the line lock: the numbers are the
cost above kw_serial_write_text(). tests/emu/qemu/native_apps.py counts the instructions of the whole path. The limits on
cycles, stack and bytes are a little above the present value. How exact the cycles of the Cortex-M3 are is said in scripts/kwemu/README.md.

Exit status: 0 good, 1 bad, 77 a compiler is missing."""
import argparse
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
from kwemu import Machine                                                       # noqa: E402

ARM_CC = 'arm-none-eabi-gcc'
CFLAGS = ('-mthumb -Os -std=c11 -ffreestanding -ffunction-sections -fdata-sections -nostdlib -Wall -Wextra -Werror -Wshadow '
          '-Wstrict-prototypes -Wundef -DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP -DKW_CFG_NUM_CORES=1 -DKW_CFG_FMT_LL=0 '
          '-DKW_CFG_DRIVER_MODEL=1').split()
RAM, SP, BUFFER, STRINGS = (0x20000000 + n for n in (0, 0x20000, 0x30000, 0x31000))
PORT = 0x40002000                                                               # as in print/print.c
    # print/print.c와 같다.
STACK = 1024
# Most bytes of the functions of kw_fmt.c above kw_vfmt() and of kw_print.c, on both CPUs. These limits and those of the cases
# are for GCC 13.3 (ratchet.py).
# 두 CPU에서 kw_fmt.c의 kw_vfmt() 위쪽 함수들과 kw_print.c 함수들이 차지할 수 있는 최대 바이트 수다. 이 한도와 사례별 한도는 GCC
# 13.3 기준이다(ratchet.py).
BYTES = {('kw_vsnprintf', 'kw_snprintf'): 99, ('kw_vprint', 'print_flush'): 103,
         ('kw_serial_vprintf', 'kw_printf', 'put_serial'): 84}

# function, arguments behind buffer and size (int: a word, bytes: a string), text, pieces; most cycles, most stack per CPU
# 함수, 버퍼와 크기 뒤의 인수(int는 한 워드, bytes는 문자열), 텍스트, 조각 순이다. CPU별 최대 사이클 수와 최대 스택 사용량도 둔다.
CASES = [
    ('kw_snprintf', (b'%d', 12345), '12345', 0, {'cortex-m3': (572, 148), 'cortex-m0': (706, 156)}),
    ('kw_snprintf', (b'%s=%lu', b'level', 42), 'level=42', 0, {'cortex-m3': (828, 152), 'cortex-m0': (1032, 160)}),
    ('kw_printf', (b'%d\n', 12345), '12345\n', 1, {'cortex-m3': (755, 228), 'cortex-m0': (921, 236)}),
    ('kw_printf', (b'%s: %d argument(s), up %lu ms %08lx\n', b'hello', 2, 123456, 0xBEEF),
     'hello: 2 argument(s), up 123456 ms 0000beef\n', 2, {'cortex-m3': (2578, 248), 'cortex-m0': (3249, 264)}),
]


def build(out, cpu):
    elf = os.path.join(out, f'print.{cpu}.elf')
    include = [f'-I{os.path.join(ROOT, d)}' for d in ('tests/emu/print', 'include', 'arch/arm/include', 'soc/emu_m0')]
    dt_run.must([ARM_CC, '-mcpu=' + cpu, *CFLAGS, *include, '-Wl,-T,' + os.path.join(ROOT, 'tests/emu/crt/link.ld'), '-Wl,-e,test_main',
                 *(os.path.join(ROOT, f) for f in ('tests/emu/print/print.c', 'lib/utils/kw_print.c', 'lib/utils/kw_fmt.c')),
                 '-lgcc', '-o', elf])
    return elf


class Program:
    def __init__(self, path, cpu):
        self.machine = Machine(1, schedule='cycles', cpu=cpu)
        self.machine.map_rom(0, 0x40000)        # tests/emu/crt/link.ld
                                                # tests/emu/crt/link.ld 참조
        self.machine.map_ram(RAM, 0x40000, fill=0xA5)
        self.machine.map_mmio(PORT, 8, lambda addr, size, core: 0, self.port)
        self.elf = self.machine.load_elf(path)
        self.pieces, self.address = [], 0

    def port(self, addr, size, value, core):
        """The two registers of print.c: address, then length of a piece."""
        if addr == PORT:
            self.address = value
        else:
            self.pieces.append(self.machine.read_bytes(self.address, value))

    def run(self, function, args):
        """Returns the text, the result, the number of pieces, cycles and bytes of stack."""
        m, cpu = self.machine, self.machine.cores[0]
        words, strings = [BUFFER, 64] if function == 'kw_snprintf' else [], STRINGS
        for arg in args:
            if isinstance(arg, bytes):
                m.write_bytes(strings, arg + b'\0')
                words.append(strings)
                strings += len(arg) + 1
            else:
                words.append(arg)
        m.write_bytes(BUFFER, b'\xA5' * 80)
        m.write_bytes(SP - STACK, b'\xA5' * STACK)
        self.pieces = []
        start = cpu.cycles
        result = cpu.call(self.elf.symbol(function), *words, sp=SP, max_steps=200_000)
        cycles = cpu.cycles - start
        stack = STACK - next(i for i, b in enumerate(m.read_bytes(SP - STACK, STACK)) if b != 0xA5)
        text = b''.join(self.pieces) if function == 'kw_printf' else m.read_bytes(BUFFER, 80).split(b'\0')[0]
        return text.decode('latin-1'), result, len(self.pieces), cycles, stack - 4 * len(words[4:])


def judge(measured, want, pieces, limits):
    """What is wrong with one run."""
    text, result, calls, cycles, stack = measured
    return [name for name, bad in (('text', text != want), ('result', result != len(want)), ('pieces', calls != pieces),
                                   ('cycles', cycles > limits[0]), ('stack', stack > limits[1])) if bad]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--out')
    a = p.parse_args()
    if not shutil.which(ARM_CC):
        print(f'no {ARM_CC}')
        return 77
    bad = 0
    with tempfile.TemporaryDirectory(prefix='kwprint-') as temporary:
        out = a.out or temporary
        os.makedirs(out, exist_ok=True)
        for cpu in ('cortex-m3', 'cortex-m0'):
            program = Program(build(out, cpu), cpu)
            for names, most in BYTES.items():
                size, most = sum(program.elf.sizes[n] for n in names), ratchet.limit(most)
                print(f'{cpu}: {" ".join(names)}: {size} bytes, limit {most}')
                bad += size > most
            for function, args, want, pieces, limits in CASES:
                measured = program.run(function, args)
                limits = tuple(map(ratchet.limit, limits[cpu]))
                wrong = judge(measured, want, pieces, limits)
                print(f'{cpu}: {function}({args[0].decode()!r}): {measured[3]} cycles, {measured[4]} bytes of stack'
                      + (f'  FAIL {", ".join(wrong)}: {measured}' if wrong else ''))
                bad += bool(wrong)
                # negative controls: each of the checks notices a wrong expectation
                # 음성 대조군으로 각 검사가 잘못된 기댓값을 잡아내는지 본다.
                controls = (judge(measured, want + '.', pieces, limits), judge(measured, want, pieces + 1, limits),
                            judge(measured, want, pieces, (measured[3] - 1, STACK)), judge(measured, want, pieces, (10**6, measured[4] - 1)))
                bad += [c[-1:] for c in controls] != [['result'], ['pieces'], ['cycles'], ['stack']] and not wrong
    print('FAILED' if bad else 'ok')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())

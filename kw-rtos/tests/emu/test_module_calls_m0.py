#!/usr/bin/env python3
"""Calls of a loadable module into its firmware as real Cortex-M3 and Cortex-M0 machine code on scripts/kwemu.

  test_module_calls_m0.py [--out DIR]

Builds the firmware stub tests/emu/modcall/fw.c with an export table and, once, the module of the same directory in two
forms: calls through a literal and BLX, as kw_add_module() builds them, and calls through veneers, as older files have them.
The firmware itself applies the fix-ups. Both files have to run in code RAM and in data RAM, also in a second firmware whose
functions lie elsewhere, and are refused by a third one that lacks an export. The firmware contains the calling
functions, too, with direct calls: the difference is what an import costs. It is limited for literals, and the veneers, which
are dearer, show that the comparison sees a difference.

Exit status: 0 good, 1 bad, 77 the compiler is missing."""
import argparse
import os
import shutil
import signal
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SCRIPTS = os.path.join(ROOT, 'scripts')
sys.path[:0] = [SCRIPTS, HERE]
import kwelf                                                                    # noqa: E402
import kwmod                                                                    # noqa: E402
import ratchet                                                                  # noqa: E402
from kwemu import Machine, devices                                              # noqa: E402

CC = 'arm-none-eabi-gcc'
CPUS = ('cortex-m3', 'cortex-m0')
WARN = '-std=c11 -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes'.split()
SOURCES = os.path.join(HERE, 'modcall')
PLACES = {'code RAM': 0x10010000, 'data RAM': 0x20004000}
FILE = 0x20010000                                               # where the units of the file lie during the load
                                                                # 로드 중에 파일의 각 단위가 놓이는 위치
WANT = {'call1': 108, 'call3': 218, 'call5': 43218, 'three_calls': 324, 'weak_calls': 70021, 'call_other_file': 215}
# Cycles that a call through a literal may cost more than BL: measured with GCC 13.3. Another version may load an argument in
# another order, which is one cycle; a veneer, the dearer form, costs 4 and more.
# 리터럴을 통한 호출이 BL보다 더 쓸 수 있는 사이클 수다. GCC 13.3으로 측정했다. 다른 버전에서는 인수를 읽는 순서가 달라져 1사이클
# 차이가 날 수 있다. 비용이 더 큰 veneer는 4사이클 이상 걸린다.
LIMIT = 2 if ratchet.same_compiler(CC) else 3
bad = []


def check(what, have, want):
    if have != want:
        bad.append(what)
        print(f'FAILED: {what}: {have}, expected {want}')


def run(*cmd):
    """Runs a command in a process group of its own, which ends as a whole when the time is up."""
    with subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True) as child:
        try:
            text, _ = child.communicate(timeout=120)
        except BaseException:
            os.killpg(child.pid, signal.SIGKILL)
            raise
    if child.returncode:
        raise SystemExit(f'{" ".join(cmd)}\n{text}')
    return text


def tool(*args):
    return run(sys.executable, '-B', os.path.join(SCRIPTS, 'kwmod.py'), *args)


def firmware(cpu, out, name, optimize, gap=0, without=''):
    """The firmware stub: (ELF file, key file). gap: bytes in front of its functions."""
    def at(file):
        return os.path.join(out, name + file)

    flags = ['-mcpu=' + cpu, '-mthumb', *WARN, optimize, '-ffreestanding', '-ffunction-sections',
             '-I' + os.path.join(ROOT, 'include'), '-I' + SOURCES]
    source = os.path.join(SOURCES, 'fw.c')
    if without:                                                 # the same firmware without one line
                                                                # 같은 펌웨어에서 한 줄만 뺐다.
        with open(source, encoding='utf-8') as f:
            text = f.read()
        assert f'KW_EXPORT(app, {without});\n' in text
        source = at('.fw.c')
        with open(source, 'w', encoding='utf-8') as f:
            f.write(text.replace(f'KW_EXPORT(app, {without});\n', ''))
    for file, text in (('.flags', '\n'.join(flags)), ('.sources', source), ('.gap.S', f'.section .vectors.z, "a"\n.space {gap}\n')):
        with open(at(file), 'w', encoding='utf-8') as f:
            f.write(text + '\n')
    tool('exports', '--cpu', cpu, '--json', at('.json'), '--keys', at('.keys'), '--cc', CC, '--cflags-file', at('.flags'),
         '--sources', at('.sources'))
    tool('table', '--json', at('.json'), '--groups', 'ALL', '-o', at('.exports.c'))
    files = [source, at('.exports.c'), *(os.path.join(SOURCES, f) for f in ('calls.c', 'more.c'))]
    run(CC, *flags, '-nostdlib', '-Wl,-T,' + os.path.join(HERE, 'crt', 'link.ld'), '-Wl,-u,fix_up',
        os.path.join(HERE, 'crt', 'start.S'), at('.gap.S'), *files, '-lgcc', '-o', at('.elf'))
    return at('.elf'), at('.keys')


def module(cpu, out, name, keys, *options):
    """The module in one of its forms: (parsed file, its ELF file, what kwmod.py stubs said)."""
    def at(file):
        return os.path.join(out, name + file)

    core = ['-mcpu=' + cpu, '-mthumb']
    flags = [*core, *WARN, '-Os', '-ffreestanding', '-I' + SOURCES, '-DKW_MODULE_BUILD=1', '-mword-relocations', '-fno-common', '-fno-pic', *options]
    objects = []
    for file in ('calls', 'more', 'main'):
        objects.append(at(f'.{file}.o'))
        run(CC, *flags, '-c', os.path.join(SOURCES, file + '.c'), '-o', objects[-1])
    libgcc = run(CC, *core, '-print-libgcc-file-name').strip()
    said = tool('stubs', '--cpu', cpu, '--keys', keys, '--libgcc', libgcc, '-o', at('.S'), *objects)
    run(CC, *core, '-nostdlib', '-nostartfiles', '-Wl,-q', '-Wl,-e,0', '-Wl,-T' + os.path.join(SCRIPTS, 'kwmod.ld'),
        '-Wl,--fatal-warnings', *objects, at('.S'), '-lgcc', '-o', at('.elf'))
    tool('pack', '--cpu', cpu, '--type', 'app', '--name', name, '--stack', '256', '-o', at('.kwm'), at('.elf'))
    return kwmod.Kwm(at('.kwm')), kwelf.Elf(at('.elf')), said.strip()


class Board:
    """A machine that runs one firmware."""

    def __init__(self, elf, cpu):
        self.machine, self.elf = Machine(schedule='cycles', cpu=cpu), kwelf.Elf(elf)
        self.machine.map_rom(0, 0x40000)                        # crt/link.ld
                                                                # crt/link.ld 참조
        self.machine.map_ram(0x20000000, 0x40000, fill=0xA5)
        self.machine.map_ram(0x10000000, 0x20000, fill=0xA5)
        devices.Console(0x40000000).attach(self.machine)
        self.machine.load_elf(elf)
        self.machine.reset()
        self.machine.run(100000)
        check('start code of the firmware', self.machine.exit_code, 0)
        self.core = self.machine.cores[0]
        self.stopped = None

        def fault(_, why):
            self.stopped = why
            self.machine.stop('fault ' + why)

        self.machine.on_fault = fault

    def call(self, address, *args):
        """-> (result, cycles)"""
        before = self.core.cycles
        return self.core.call(address, *args, sp=0x2003F000), self.core.cycles - before

    def load(self, m, base):
        """What a loader does with the file; the firmware applies the fix-ups. Returns 0 or the key that is missing."""
        units = m.data[40 + m.image:-4]
        self.machine.write_bytes(base, m.data[40:40 + m.image] + bytes(m.bss))
        self.machine.write_bytes(FILE, units)
        return self.call(self.elf.symbol('fix_up'), base, FILE, len(units) // 2)[0]


def exercise(board, address, where):
    """Runs every function of calls.c; address(name) says where it is. Returns {name: cycles}."""
    cycles = {}
    for name, want in WANT.items():
        result, cycles[name] = board.call(address(name), 7)
        check(f'{where}: {name}(7)', result, want)
    result, cycles['call_wide'] = board.call(address('call_wide'), 7)
    check(f'{where}: call_wide(7)', (result, board.core.regs[1]), (0, 8))
    count = board.elf.symbol('fw_count')
    before = board.machine.read32(count)
    result, cycles['use_data'] = board.call(address('use_data'), 2)
    check(f'{where}: use_data(2)', (result, board.machine.read32(count)), (before + 2 + 41 + 43, before + 2))
    result, cycles['divide'] = board.call(address('divide'), 1000, 7)
    check(f'{where}: divide(1000, 7)', result, 142)
    check(f'{where}: address_of()', board.call(address('address_of'))[0] & ~1, board.elf.symbol('fw_1') & ~1)
    want = [101, 6, before + 2, 109, 12, 40, 0xFFFFFFFF]
    check(f'{where}: pick()', [board.call(address('pick'), v)[0] for v in range(7)], want)
    return cycles


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--out', help='directory for the files that are built; default: a temporary one')
    a = p.parse_args()
    if not shutil.which(CC):
        print('no ' + CC)
        return 77
    with tempfile.TemporaryDirectory(prefix='kwcalls-') as temporary:
        for cpu in CPUS:
            print(cpu)
            exercise_cpu(cpu, os.path.join(a.out or temporary, cpu))
    print('FAILED' if bad else 'ok')
    return 1 if bad else 0


def exercise_cpu(cpu, out):
    """Both forms of the module in every firmware, on one CPU."""
    os.makedirs(out, exist_ok=True)
    first, keys = firmware(cpu, out, 'first', '-Os')
    moved, moved_keys = firmware(cpu, out, 'moved', '-O2', gap=1000)
    lacking, _ = firmware(cpu, out, 'lacking', '-Os', without='fw_5')
    with open(keys, encoding='utf-8') as f, open(moved_keys, encoding='utf-8') as g:
        check(f'{cpu}: keys of the two firmwares', f.read() == g.read(), True)
    forms = {'literal': module(cpu, out, 'literal', keys, '-mlong-calls'), 'veneer': module(cpu, out, 'veneer', keys)}
    direct = None
    for name, elf in ((f'{cpu}, first firmware', first), (f'{cpu}, second firmware', moved)):
        board = Board(elf, cpu)
        own = exercise(board, board.elf.symbol, name)
        direct = direct or own
        for form, (m, module_elf, _) in forms.items():
            for place, base in PLACES.items():
                where = f'{name}, {form}, {place}'
                check(f'{where}: load', board.load(m, base), 0)
                cycles = exercise(board, lambda n, base=base, module_elf=module_elf: base + module_elf.symbol(n), where)
                if elf == first:
                    extra = {n: cycles[n] - own[n] for n in ('call1', 'call3', 'call5', 'three_calls')}
                    print(f'  {form:8s} {place}: ' + ', '.join(f'{n} {cycles[n]} ({extra[n]:+d})' for n in extra))
                    calls = {n: 3 if n == 'three_calls' else 1 for n in extra}
                    check(f'{where}: calls that cost more than {LIMIT} cycles too much',
                          [n for n in extra if extra[n] > LIMIT * calls[n]], [] if form == 'literal' else list(extra))
        check(f'{name}: no fault', board.stopped, None)
    board = Board(lacking, cpu)
    missing = {n: k for n, (k, _, _) in kwmod.Keys(keys).names.items()}['fw_5']
    for form, (m, _, _) in forms.items():
        check(f'{cpu}: firmware without fw_5, {form}', board.load(m, PLACES['code RAM']), missing)
    print('  direct   in the firmware: ' + ', '.join(f'{n} {direct[n]}' for n in ('call1', 'call3', 'call5', 'three_calls')))
    for form, (m, _, said) in forms.items():
        print(f'  {form:8s} image {m.image}, {len(m.imports)} imports, {(len(m.data) - 44 - m.image) // 2} fix-ups; ' +
              said.split('\n')[-1])
    check(f'{cpu}: a module with literals is smaller', forms['literal'][0].image < forms['veneer'][0].image, True)


if __name__ == '__main__':
    sys.exit(main())

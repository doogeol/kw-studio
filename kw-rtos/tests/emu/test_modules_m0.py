#!/usr/bin/env python3
"""Loadable modules as real machine code: built once, loaded by the real loader into several firmwares on scripts/kwemu.

  test_modules_m0.py [--cpu cortex-m0|cortex-m3] [--out DIR]
  test_modules_m0.py --modhost ELF --modules DIR

Without --modhost: builds the test firmware tests/emu/modules/fw.c, which has subsys/module/kw_module.c and an export table in
it, and the modules of the same directory. The modules are built with the keys of firmware X and never again:

  A   exports less than X                      every module runs, at four load addresses, in pieces of four sizes
  B   another optimization, all addresses move the same files, the same results
  C   one structure and one prototype changed  exactly the modules that use them are refused, with the right key
  D   a derived chip: other addresses of code RAM and data RAM, modules in code RAM, four cores, one export less

A and B also get damaged and foreign files: the right error, nothing has run, no byte is lost. `kwmod.py check` has to say
of every module and firmware what the loader says. Then defects are planted in the loader; each has to be found.

With --modhost (target test-modules): starts the image `modhost` of this tree from its reset on the simulator, with the real
kernel, and sends the module files of DIR, those of samples/modules, through its shell (modules/samples.py).

Exit status: 0 good, 1 bad, 77 the compiler is missing."""
import argparse
import os
import resource
import shutil
import signal
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SCRIPTS = os.path.join(ROOT, 'scripts')
SOURCES = os.path.join(HERE, 'modules')
sys.path[:0] = [SCRIPTS, SOURCES]
import kwelf                                                                    # noqa: E402
import samples                                                                  # noqa: E402
from samples import flip, patch                                                  # noqa: E402
from kwemu import EmuError, Machine, bootstub, devices                          # noqa: E402

CC = 'arm-none-eabi-gcc'
KINDS = {'cortex-m0': 'KW_CPU_KIND_CM0', 'cortex-m3': 'KW_CPU_KIND_CM3'}
WARN = '-std=c11 -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wundef'.split()
OPTIONS = ('KW_CFG_MODULES=1 KW_CFG_SHELL=0 KW_CFG_FS=0 KW_CFG_WORKQ=0 KW_CFG_DRIVER_MODEL=0 KW_CFG_DRIVER_MODULES=0 '
           'KW_CFG_LOCK_STATS=1').split()              # fw.c defines the locks: not in place
                                                       # fw.c가 잠금을 정의하므로 제자리 구현은 쓰지 않는다.
ONE_CORE = ('-DKW_CFG_NUM_CORES=1',)
LOADER = ('subsys/module/kw_module.c', 'subsys/module/kw_export.c', 'lib/utils/kw_crc.c')
LIBGCC = ('lib/libgcc/kw_libgcc.c', 'lib/libgcc/kw_libgcc64.c', 'lib/libgcc/kw_libgcc64s.c')      # their export lines
    # 각 항목의 내보내기 행
MODULES = {'tmod': ('tmod_a.c', 'tmod_b.c'), 'tapp': ('tapp.c',), 'tbad': ('tbad.c',), 'tobj': ('tobj.c',),
           'tother': ('tother.c',), 'tmain': ('tmain.c',)}
MAIN = ('--type', 'app', '--name', 'tmain', '--stack', '1024')                  # tmain has no KW_APP()
    # tmain에는 KW_APP()이 없다.
OFFSETS, CHUNKS = (0, 8, 1000, 4112), (0x10000, 1, 7, 64)
KW_EAGAIN, KW_EINVAL, KW_ENOMEM, KW_EBUSY, KW_EEXIST, KW_ENOEXEC, KW_EVERSION, KW_ENOSYM = -2, -3, -6, -7, -8, -9, -10, -16
MAX_STEPS = 3_000_000                       # of one call into the firmware; the longest needs a third
                                            # 펌웨어를 한 번 호출할 때의 한도다. 가장 긴 호출도 1/3이면 된다.
RUN_CPU, DEFECT_CPU = 240, 60               # seconds of processor time: the whole run without the defects; one defect
                                            # 프로세서 시간(초)이다. 결함이 없는 전체 실행과 결함 하나당 시간이다.

# Planted defects: (what is wrong, file, text, text in its place). The first ones are in the fix-ups.
# 심어 둔 결함은 (잘못된 점, 파일, 원문, 대체문) 순이다. 앞쪽 결함은 주소 보정에 있다.
DEFECTS = (
    ('the key stays in the slot', LOADER[0], '        w = 0;\n    }\n    *p = w + ld->cur;', '    }\n    *p = w + ld->cur;'),
    ('the addend of a fix-up is lost', LOADER[0], '*p = w + ld->cur;', '*p = ld->cur;'),
    ('OR instead of a sum', LOADER[0], '*p = w + ld->cur;', '*p = w | ld->cur;'),
    ('sites of an import get the load address', LOADER[0], '    *p = w + ld->cur;\n',
     '    *p = w + ld->cur;\n    ld->cur = (uint32_t)(uintptr_t)image(ld->mod);\n'),
    ('the first addend is the block, not the image', LOADER[0], 'ld->cur = (uint32_t)(uintptr_t)image(m);',
     'ld->cur = (uint32_t)(uintptr_t)m;'),
    ('a fix-up one word behind the image', LOADER[0], 'index >= ld->hdr.image_words', 'index > ld->hdr.image_words'),
    ('no weak imports', LOADER[0], 'if (!ld->cur && (w & 1u) && !ld->miss)', 'if (!ld->cur && !ld->miss)'),
    ('a weak import is not looked up', LOADER[0], 'kw_export_find(w | 1u)', 'kw_export_find(w)'),
    ('a missing import is 0', LOADER[0], 'ld->miss = w; ', 'w = 0; '),
    ('the last missing import is reported', LOADER[0], '(w & 1u) && !ld->miss)', '(w & 1u))'),
    ('the image is aligned to 8 only', LOADER[0], '(uintptr_t)1 << m->align;', '8u;'),
    ('the Thumb bit of the entry point', LOADER[0], ' + KW_CPU_KIND_IS_THUMB(KW_CPU_KIND);', ';'),
    ('bss is not cleared', LOADER[0], 'memset(image(m) + 4u * h->image_words, 0, 4u * h->bss_words);', ''),
    ('no code sync', LOADER[0], 'kw_arch_code_sync(image(m), 4u * h->image_words);', ''),
    ('the search misses the first export', LOADER[1], 'uint32_t lo = 0,', 'uint32_t lo = 1,'),
    ('the search leaves out a neighbour', LOADER[1], 'lo = mid + 1u;', 'lo = mid + 2u;'),
)


class Found(Exception):
    """The first bad check of a run with a planted defect."""


class Checks:
    def __init__(self, stop=False):
        self.count, self.bad, self.stop, self.where = 0, 0, stop, ''

    def __call__(self, what, have, want=True):
        self.count += 1
        if have != want:
            self.bad += 1
            text = f'{self.where}{what}: {have!r}, expected {want!r}'
            if self.stop:
                raise Found(text)
            print('FAILED: ' + text)


def run(*cmd, good=(0,)):
    """Runs a command in a process group of its own, which ends as a whole when the time is up -> (exit status, output). It
    inherits the limit of processor time; the clock on the wall also runs while the computer has halted this test."""
    with subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True) as child:
        try:
            text, _ = child.communicate(timeout=900)
        except BaseException:
            if child.poll() is None:
                os.killpg(child.pid, signal.SIGKILL)
            raise
    if child.returncode not in good:
        raise SystemExit(f'{" ".join(cmd)}\n{text}')
    return child.returncode, text


def tool(*args, good=(0,)):
    return run(sys.executable, '-B', os.path.join(SCRIPTS, 'kwmod.py'), *args, good=good)


def write(path, text):
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text)
    return path


def read_text(path):
    with open(path, encoding='utf-8') as f:
        return f.read()


class Build:
    """Compiles firmwares and modules for one CPU below the directory `out`."""

    def __init__(self, out, kind):
        self.out, self.kind = out, kind
        self.cpu = ['-mcpu=' + kind, '-mthumb']
        self.libgcc = run(CC, *self.cpu, '-print-libgcc-file-name')[1].strip()
        os.makedirs(os.path.join(out, 'modules'), exist_ok=True)

    def flags(self, defines):
        return [*self.cpu, *WARN, '-ffreestanding', '-ffunction-sections', '-fdata-sections', '-DKW_CPU_KIND=' + KINDS[self.kind],
                '-DKW_DT_IRQ_PRIO_BITS=3', *('-D' + o for o in OPTIONS), *defines,
                *('-I' + os.path.join(ROOT, d) for d in ('include', 'arch/arm/include', 'soc/emu_m0')), '-I' + SOURCES,
                '-include', os.path.join(ROOT, 'include', 'kw', 'cpu_kind.h')]

    def exports(self, tag, defines):
        """Runs `kwmod.py exports` and `table` for the test firmware -> its directory with exports.keys and kw_exports.c"""
        d = os.path.join(self.out, tag)
        os.makedirs(d, exist_ok=True)
        flags = write(os.path.join(d, 'cflags.txt'), '\n'.join([*self.flags(defines), '-Os']) + '\n')
        listed = [os.path.join(SOURCES, 'fw.c'), *(os.path.join(ROOT, f) for f in LIBGCC)]
        sources = write(os.path.join(d, 'sources.txt'), '\n'.join(listed) + '\n')
        json, keys = os.path.join(d, 'exports.json'), os.path.join(d, 'exports.keys')
        tool('exports', '--cpu', self.kind, '--json', json, '--keys', keys, '--libgcc', self.libgcc, '--cc', CC,
             '--cflags-file', flags, '--sources', sources)
        tool('table', '--json', json, '--groups', 'ALL,libgcc64,libgcc64s', '-o', os.path.join(d, 'kw_exports.c'))
        return d

    def firmware(self, tag, optimize, defines, origins=(), defect=None):
        """-> the ELF file. origins: (text, new text) of the linker script. defect: see DEFECTS; the firmware `tag` exists
        without it, and only one object is compiled again."""
        d = os.path.join(self.out, tag) if defect else self.exports(tag, defines)
        script = read_text(os.path.join(SOURCES, 'fw.ld'))
        for old, new in origins:
            assert old in script
            script = script.replace(old, new)
        write(os.path.join(d, 'fw.ld'), script)
        objects = []
        for source in (os.path.join(SOURCES, 'fw.c'), *(os.path.join(ROOT, f) for f in LOADER), os.path.join(d, 'kw_exports.c')):
            made = os.path.join(d, os.path.basename(source)[:-2] + '.o')
            if defect and source == os.path.join(ROOT, defect[1]):
                text = read_text(source)
                assert text.count(defect[2]) == 1, f'{defect[1]} has no single place for the defect "{defect[0]}"'
                source = write(os.path.join(d, 'defect.c'), text.replace(defect[2], defect[3]))
                made = os.path.join(d, 'defect.o')
            if not defect or made.endswith('defect.o'):
                spy = ('-include', os.path.join(SOURCES, 'code_sync.h')) if os.path.dirname(source) != SOURCES else ()
                run(CC, *self.flags(defines), *spy, optimize, '-c', source, '-o', made)
            objects.append(made)
        elf = os.path.join(d, 'defect.elf' if defect else 'fw.elf')
        run(CC, *self.cpu, '-nostartfiles', '--specs=nosys.specs', '-Wl,--gc-sections', '-Wl,-T' + os.path.join(d, 'fw.ld'),
            *objects, '-lc', '-lgcc', '-o', elf)
        return elf

    def module(self, name, keys, *options, form=''):
        """The module `name` -> path of its file. The arguments are those of kw_add_module()."""
        def at(file):
            return os.path.join(self.out, 'modules', name + form + file)

        objects = []
        for source in MODULES[name]:
            objects.append(at('.' + source[:-2] + '.o'))
            run(CC, *(f for f in self.flags(ONE_CORE) if f not in ('-ffunction-sections', '-fdata-sections')), '-Os',
                '-DKW_MODULE_BUILD=1', '-fno-common', '-fno-pic', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables',
                '-mword-relocations', *options, '-c', os.path.join(SOURCES, source), '-o', objects[-1])
        tool('stubs', '--cpu', self.kind, '--keys', keys, '--libgcc', self.libgcc, '-o', at('.S'), *objects)
        run(CC, *self.cpu, '-nostdlib', '-nostartfiles', '-Wl,-q', '-Wl,-e,0', '-Wl,-T' + os.path.join(SCRIPTS, 'kwmod.ld'),
            '-Wl,--fatal-warnings', *objects, at('.S'), '-lgcc', '-o', at('.elf'))
        tool('pack', '--cpu', self.kind, *(MAIN if name == 'tmain' else ()), '-o', at('.kwm'), at('.elf'))
        return at('.kwm')


def fault(cpu, why):
    """on_fault of a machine: ends the run or the call at once."""
    raise EmuError('fault: ' + why, cpu)


class Firmware:
    """A machine with one test firmware in it. There is no start code: load_elf() writes .data, this class clears .bss."""
    FILE, STACK = 0x2000C000, 0x20010000                        # behind the data RAM of fw.ld
                                                                # fw.ld의 데이터 RAM 뒤쪽
    SIGNED = {'emu_boot', 'emu_load', 'emu_unload', 'emu_ref', 'emu_run_app', 'emu_wait'}

    def __init__(self, elf, kind):
        self.machine = m = Machine(cpu=kind)
        for base in (0, 0x10000000, 0x20000000):
            m.map_ram(base, 0x10000, fill=0xA5)                 # what is not cleared shows
                                                                # 지우지 않은 곳이 드러난다.
        self.elf, self.core, sections = m.load_elf(elf), m.cores[0], {s.name: s for s in kwelf.Elf(elf).sections}
        m.write_bytes(sections['.bss'].addr, bytes(sections['.bss'].size))
        m.on_fault = fault
        self.symbol = self.elf.symbol

    def call(self, name, *args):
        r = self.core.call(self.symbol(name), *(a & 0xFFFFFFFF for a in args), sp=self.STACK, max_steps=MAX_STEPS)
        return r - (1 << 32) if r >> 31 and name in self.SIGNED else r

    def load(self, data, chunk=0x10000, flags=1):
        self.machine.write_bytes(self.FILE, data)
        return self.call('emu_load', self.FILE, len(data), chunk, flags)

    def by_name(self, function, name):
        self.machine.write_bytes(self.FILE, name.encode() + b'\0')
        return self.call(function, self.FILE)

    def status(self):
        """[(name, base, size, exit code, version, refs, type, state)] as kw_mod_status_t has them"""
        rows = [struct.unpack('<16sIIiHHBB', self.machine.read_bytes(self.call('emu_status', i), 34))
                for i in range(self.call('emu_list'))]
        return [(r[0].rstrip(b'\0').decode(), *r[1:]) for r in rows]

    def reports(self):
        return [self.call('emu_report', i) for i in range(self.call('emu_nreports'))]


def use_tmod(check, fw):
    """Every function of the module tmod, which is loaded for the first time or again."""
    def dispatch(what, arg=0):
        return fw.call('emu_call', what, arg)

    write32, read32, symbol = fw.machine.write32, fw.machine.read32, fw.symbol
    check('six arguments', dispatch(0, 9), 1 + 4 + 9 + 16 + 25 + 54)
    check('64-bit result', dispatch(1, 70), 75)
    check('identity of a function address', dispatch(2), 1)
    write32(symbol('fw_var'), 1000)
    write32(symbol('fw_arr') + 12, 13)
    write32(symbol('fw_var2'), 7)
    check('imported data', dispatch(3), 1000 + 13 + 1000 + 15 + 100)
    dispatch(4, 50)
    check('imported data is written', (read32(symbol('fw_var')), read32(symbol('fw_arr') + 12)), (50, 51))
    check('imported data, read again', dispatch(3), 50 + 51 + 50 + 15 + 100)
    check('weak import that is absent', dispatch(5, 1), 0xAB5E17)
    check('weak import that is present, an alias', dispatch(6, 5), 12)
    for x, want in ((0, 11), (1, 22), (2, 42), (3, 21), (4, 0x5555), (5, 5 << 9), (6, 77), (7, 99), (200, 99)):
        check(f'switch({x})', dispatch(7, x), want)
    check('64-bit division', dispatch(8, 4), 0x100000002 // 7 & 0xFFFFFFFF)
    check('.data and .bss', (dispatch(9, 1), dispatch(9, 1)), (101, 103))
    check('table of strings', dispatch(10, 4), ord('o') + ord('n'))
    check('call at the end of a function', dispatch(11, 6), 21)
    check('32-bit division', dispatch(12, 100), 100 // 7 + 100 % 5)
    check('plain call', dispatch(13, 1), 8)
    check('KW_IMPORTED()', dispatch(14), 0b010)
    check('KW_DATA()', (dispatch(15, 5), dispatch(15, 1)), (12, 13))
    check('object with an alignment of 32', dispatch(16, 3), 1)
    check('structures are copied', dispatch(17, 5), 20)
    check('weak name in no key file', dispatch(18), 3)
    check('address of an import', dispatch(19), symbol('fw_self') | 1)
    check('branch from assembly', dispatch(20, 30), 37)
    check('one import by literal and by branch', dispatch(21, 1), 8 + 8 * 256)


def test_driver(check, fw, data, chunk):
    """The driver module tmod from its load to its unload."""
    free = fw.call('emu_free')
    syncs = fw.call('emu_get', 5)
    check('load', fw.load(data, chunk), 0)
    check('init() has run', fw.reports()[-1:], [0x1111])
    (name, base, size, _, version, refs, kind, state), = fw.status()
    check('status', (name, version, refs, kind, state, base & 31), ('tmod', 7, 0, 1, 1, 0))
    image = 4 * struct.unpack_from('<H', data, 4)[0]
    check('one code sync, of the image', tuple(fw.call('emu_get', i) for i in (3, 4, 5)), (base, image, syncs + 1))
    use_tmod(check, fw)
    block = fw.call('emu_base', base)
    check('kw_mod_base()', (block <= base < block + size, block % 8, fw.call('emu_base', block + size - 1),
                            fw.call('emu_base', block - 1), fw.call('emu_base', block + size)), (True, 0, block, 0, 0))
    check('duplicate', fw.load(data), KW_EEXIST)
    check('pin', fw.call('emu_ref', base + 16, 1), 0)
    check('unload while pinned', fw.by_name('emu_unload', 'tmod'), KW_EBUSY)
    check('unpin', [fw.call('emu_ref', *a) for a in ((base + 16, -1), (base + 16, -1), (0x100, 1))], [0, KW_EINVAL, KW_EINVAL])
    check('unload', fw.by_name('emu_unload', 'tmod'), 0)
    check('exit() has run', fw.reports()[-1:], [0x2222])
    check('memory returned', fw.call('emu_free'), free)
    check('unload again', fw.by_name('emu_unload', 'tmod'), KW_EINVAL)
    fw.call('emu_forget_reports')


def test_program(check, fw, data, name, reports, code, prio):
    free = fw.call('emu_free')
    fw.call('emu_forget_reports')
    check('load', fw.load(data), 0)
    check('stack top, priority', (fw.call('emu_get', 0) & 15, fw.call('emu_get', 1)), (0, prio))
    check('wait: it still runs', fw.by_name('emu_wait', name), KW_EAGAIN)
    fw.call('emu_run_app')
    check('what it reports', fw.reports(), reports)
    check('status', [(s[0], s[3], s[6], s[7]) for s in fw.status()], [(name, code, 2, 2)])
    fw.call('emu_reap')
    check('stays until its exit code is read', len(fw.status()), 1)
    check('exit code', fw.by_name('emu_wait', name), code)
    check('released', (fw.status(), fw.call('emu_free')), ([], free))
    check('detached: load', fw.load(data, 64, 3), 0)
    fw.call('emu_run_app')
    fw.call('emu_reap')
    check('detached: released', (fw.status(), fw.call('emu_free')), ([], free))
    check('unload while it runs', (fw.load(data), fw.by_name('emu_unload', name), fw.call('emu_free')), (0, 0, free))


def bad_files(files):
    """{what: (file, result of the loader)}"""
    t, tbad = files['tmod'], files['tbad']
    words, _, _, units = struct.unpack_from('<4H', t, 4)
    slot = next(40 + 4 * (u & 0x7FFF) for u in struct.unpack_from(f'<{units}H', t, 40 + 4 * words) if u & 0x8000)
    return {
        'unknown import': (tbad, KW_ENOSYM),
        'unknown import, damaged file': (flip(tbad, 50), KW_ENOEXEC),
        'damaged key': (flip(t, slot), KW_ENOEXEC),
        'other CPU': (patch(t, 3, b'\x04'), KW_EVERSION),
        'other format': (patch(t, 2, b'\x03'), KW_EVERSION),
        'flags': (patch(t, 23, b'\x01'), KW_EVERSION),
        'magic': (patch(t, 0, b'XY'), KW_ENOEXEC),
        'alignment': (patch(t, 22, b'\x06'), KW_ENOEXEC),
        'damaged code': (flip(t, 60), KW_ENOEXEC),
        'damaged fix-up': (flip(t, -6), KW_ENOEXEC),
        'fix-up far outside': (patch(t, len(t) - 6, b'\xff\x7f'), KW_ENOEXEC),
        'fix-up one word behind the image': (patch(t, len(t) - 6, struct.pack('<H', words)), KW_ENOEXEC),
        'truncated': (t[:-1], KW_ENOEXEC),
        'a byte too much': (t + b'\0', KW_ENOEXEC),
        'header only': (t[:24], KW_ENOEXEC),
        'empty': (b'', KW_ENOEXEC),
        'entry point outside': (patch(t, 12, b'\xff\x7f'), KW_ENOEXEC),
        'bss too large': (patch(t, 8, b'\xff\xff'), KW_ENOMEM),
        'priority': (patch(files['tapp'], 19, b'\x20'), KW_EINVAL),
    }


def test_refusals(check, fw, files, keys):
    """Nothing of a refused file has run, and nothing of it stays."""
    before = (fw.reports(), fw.call('emu_free'), [])
    for what, (data, want) in bad_files(files).items():
        check(what, fw.load(data, 16), want)
        check(what + ': nothing ran or stayed', (fw.reports(), fw.call('emu_free'), fw.status()), before)
    fw.load(files['tbad'])
    check('missing import', fw.call('emu_get', 2), keys['fw_missing'])
    check('abandoned', fw.load(files['tmod'], 64, 0), KW_EINVAL)
    check('abandoned: nothing stays', (fw.reports(), fw.call('emu_free'), fw.status()), before)


def test_all(check, tag, elf, kind, files, keys, offsets=OFFSETS, chunks=CHUNKS):
    for offset in offsets:
        fw = Firmware(elf, kind)
        check.where = f'{tag}, arena + {offset}: '
        check('boot', fw.call('emu_boot', offset), 0)
        for chunk in chunks:
            check.where = f'{tag}, arena + {offset}, pieces of {chunk}: '
            test_driver(check, fw, files['tmod'], chunk)
        check.where = f'{tag}, arena + {offset}: tapp: '
        test_program(check, fw, files['tapp'], 'tapp', [sum(b'tapp'), sum(b'tappalpha'), sum(b'tappalphabe'), 0x600D], 303, 10)
        check.where = f'{tag}, arena + {offset}: tmain: '
        test_program(check, fw, files['tmain'], 'tmain', [8], 11, 29)
        check.where = f'{tag}, arena + {offset}: '
        test_refusals(check, fw, files, keys)
        check('two modules at once', [fw.load(files[n]) for n in ('tobj', 'tmod')], [0, 0])
        use_tmod(check, fw)
        check('two modules: unload', [fw.by_name('emu_unload', n) for n in ('tobj', 'tmod')], [0, 0])


def read_keys(path):
    """{name: key} of a file exports.keys"""
    return {f[2]: int(f[0], 16) for f in map(str.split, read_text(path).splitlines()[1:])}


def test_search(check, tag, elf, kind, keys):
    """The search finds every export of the table, in Thumb form if it is a function, and nothing beside them."""
    fw, check.where = Firmware(elf, kind), f'{tag}: '
    for name, key in keys.items():
        address = fw.symbol('fw_present' if name == 'fw_present_weak' else name)
        check(f'search: {name}', fw.call('kw_export_find', key), address)
    missing = [k for key in keys.values() for k in (key - 2, key + 2) if 0 < k < 1 << 32 and k not in keys.values()]
    check('search: other keys', [k for k in (1, 0xFFFFFFFF, *missing) if fw.call('kw_export_find', k)], [])


def test_changed(check, elf, kind, files, keys):
    """Another version of one structure and of one prototype."""
    check.where, fw = 'C: ', Firmware(elf, kind)
    fw.call('emu_boot', 0)
    free = fw.call('emu_free')
    for name, symbol in (('tobj', 'fw_obj_sum'), ('tmod', 'fw_six')):
        check(f'{name} is refused', (fw.load(files[name]), fw.call('emu_get', 2), fw.call('emu_free'), fw.status()),
              (KW_ENOSYM, keys[symbol], free, []))
    check('tother loads', (fw.load(files['tother']), fw.reports()), (0, [107]))
    check('programs load', [fw.load(files[n]) for n in ('tapp', 'tmain')], [0, 0])


def test_derived(check, elf, kind, files, keys):
    check.where, fw = 'D: ', Firmware(elf, kind)
    check('boot', fw.call('emu_boot', 0), 0)
    free = fw.call('emu_free')
    check('tmod needs the missing export', (fw.load(files['tmod']), fw.call('emu_get', 2), fw.call('emu_free')),
          (KW_ENOSYM, keys['fw_wide'], free))
    check('drivers load', (fw.load(files['tobj']), fw.load(files['tother'], 7), fw.reports()), (0, 0, [1023, 107]))
    start = fw.symbol('__code_free')
    check('they are in code RAM', [start <= s[1] < 0x10010000 for s in fw.status()], [True, True])
    check('data RAM', 0x20004000 <= fw.symbol('fw_arr') < 0x2000C000)
    for name, code in (('tapp', 303), ('tmain', 11)):
        check('program ' + name, (fw.load(files[name]), fw.call('emu_run_app'), fw.by_name('emu_wait', name)), (0, 0, code))


def test_defects(build, files, keys, table):
    """-> the names of the defects that no check has found"""
    missed = []
    for defect in DEFECTS:
        used = sum(resource.getrusage(resource.RUSAGE_SELF)[:2])
        resource.setrlimit(resource.RLIMIT_CPU, (int(used) + DEFECT_CPU, resource.RLIM_INFINITY))
        elf = build.firmware('A', '-Os', ONE_CORE, defect=defect)
        check = Checks(stop=True)
        try:
            test_all(check, 'A', elf, build.kind, files, keys, (1000,), (7,))
            test_search(check, 'A', elf, build.kind, table)
        except (Found, EmuError) as e:
            print(f'  planted: {defect[0]}: ' + str(e).split('\n')[0][:150])
        else:
            print(f'  planted: {defect[0]}: NOT FOUND')
            missed.append(defect[0])
    return missed


def test_own(kind, out):
    """All firmwares and modules of this directory -> exit status"""
    check, build = Checks(), Build(out, kind)
    derived = [('ORIGIN = 0x00000000', 'ORIGIN = 0x10000000'),
               ('ORIGIN = 0x20000000, LENGTH = 48K', 'ORIGIN = 0x20004000, LENGTH = 32K')]
    four = ('-DFW_D', '-DKW_CFG_NUM_CORES=4', '-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK')
    sdk = os.path.join(build.exports('X', (*ONE_CORE, '-DFW_X')), 'exports.keys')
    paths = {n: build.module(n, sdk, '-mlong-calls') for n in MODULES}
    files = {}
    for name, path in paths.items():
        with open(path, 'rb') as f:
            files[name] = f.read()
    elves = {'A': build.firmware('A', '-Os', ONE_CORE),
             'B': build.firmware('B', '-O2', (*ONE_CORE, '-DFW_B')),
             'C': build.firmware('C', '-Os', (*ONE_CORE, '-DFW_C')),
             'D': build.firmware('D', '-Os', four, derived)}
    keys = read_keys(sdk)
    table = read_keys(os.path.join(out, 'A', 'exports.keys'))
    a, b = (Firmware(elves[t], kind) for t in 'AB')
    check('B has other addresses than A', [n for n in ('fw_six', 'fw_report', 'fw_arr', 'fw_var', 'kw_export_find')
                                           if a.symbol(n) == b.symbol(n)], [])
    for tag in 'AB':
        test_search(check, tag, elves[tag], kind, table)
        test_all(check, tag, elves[tag], kind, files, keys)
        print(f'{tag}: {check.count} checks so far, {check.bad} bad')
    # calls through veneers, as files built without -mlong-calls have them
    # -mlong-calls 없이 빌드한 파일처럼 veneer를 통해 호출한다.
    with open(build.module('tmod', sdk, form='.veneers'), 'rb') as f:
        veneers = f.read()
    check.where, fw = 'A, module with veneers: ', Firmware(elves['A'], kind)
    fw.call('emu_boot', 0)
    test_driver(check, fw, veneers, 64)
    check.where = ''
    check('a module with literals is smaller', len(files['tmod']) < len(veneers))
    test_changed(check, elves['C'], kind, files, keys)
    test_derived(check, elves['D'], kind, files, keys)
    # what the loader has refused above, and why
    # 위에서 로더가 거부한 항목과 이유
    refused = {'A': {'tbad': 'fw_missing'}, 'B': {'tbad': 'fw_missing'}, 'D': {'tbad': 'fw_missing', 'tmod': 'fw_wide'},
               'C': {'tbad': 'fw_missing', 'tmod': 'fw_six', 'tobj': 'fw_obj_sum'}}
    for tag, names in refused.items():
        check.where = f'kwmod.py check, {tag}: '
        for name, path in paths.items():
            status, text = tool('check', '--keys', os.path.join(out, tag, 'exports.keys'), path, good=(0, 1))
            check(name, status, int(name in names))
            if name in names:
                check(name + ': the import is named', f'0x{keys[names[name]]:08x}' in text)
    missed = test_defects(build, files, keys, table)
    print(f'modules on a {kind}: {check.count} checks, {check.bad} bad; {len(DEFECTS)} planted defects, {len(missed)} not found')
    return int(bool(check.bad or missed))


class Image:
    """The image modhost on a board of the simulator: what samples.py needs of a host."""
    data = 0x60000000                                           # RAM of the test, unknown to the image
                                                                # 이미지가 모르는 테스트용 RAM

    def __init__(self, path, number):
        self.path, self.machine = path, None
        self.cpu = {2: 'cortex-m0plus', 3: 'cortex-m3'}.get(number, 'cortex-m0')         # KW_CPU_KIND_xxx
            # KW_CPU_KIND_xxx 상수

    def start(self, machine=None):
        """Resets core 0 into the image, in a new machine or again in this one, RAM as it is, and runs its start code up to
        main() -> (machine, symbol)"""
        m, reason = machine, bootstub.SOFTWARE
        if not m:
            m, reason = Machine(cpu=self.cpu, **(dict(vtor=True, mpu=True) if self.cpu == 'cortex-m0plus' else {})), bootstub.POWER_ON
            m.map_rom(0, 0x4000)
            for base, size in ((0x10000000, 0x20000), (0x20000000, 0x10000), (self.data, 0x40000)):
                m.map_ram(base, size, fill=0xA5)
            if self.cpu != 'cortex-m3':
                devices.Console(0x40000000).attach(m)           # soc/emu_m0
                                                                # soc/emu_m0 참조
                devices.Smp(0x40001000, irq=31).attach(m)
            else:
                m.map_ram(0x40000000, 0x20000)                  # another chip: registers without a function
                                                                # 다른 칩이라 레지스터가 아무 기능도 하지 않는다.
            m.load_elf(self.path)
            m.on_fault = fault
        self.machine, self.core, self.symbol = m, m.cores[0], m.elfs[-1].symbol
        self.read, self.write = m.read_bytes, m.write_bytes
        m.reset(vector_table=self.symbol('kw_vectors'))
        bootstub.prepare(m, cores=1, reason=reason)
        end = m.run(MAX_STEPS, until=self.symbol('main'))
        if end != 'until':
            raise EmuError(f'the start code has not come to main(): {end}', self.core)
        return m, self.symbol

    def call(self, name, *args):
        r = self.core.call(self.symbol(name), *(a & 0xFFFFFFFF for a in args), sp=self.data + 0x40000)
        return r - (1 << 32) if r >> 31 else r

    def run_thread(self, sp):
        """Runs a new thread to its end, from the context that the kernel has made for its first switch: r4 to r11, then what an
        exception stacks (r0 to r3, r12, lr, pc, xPSR)."""
        frame, core = struct.unpack('<16I', self.read(sp, 64)), self.core
        saved = core.regs[:], core.xpsr
        core.regs = [*frame[8:12], *frame[:8], frame[12], sp + 64, frame[13], frame[14]]
        end = self.machine.run(MAX_STEPS, until=self.symbol('kw_thread_exit'))
        if end != 'until':
            raise EmuError(f'a thread did not end: {end}', core)
        core.regs, core.xpsr = saved


def test_modhost(path, folder):
    """The image modhost of a build with its modules -> exit status"""
    check, files = Checks(), samples.read_modules(folder)
    missing = [n for n in ('hello', 'counter', 'shellcmd', 'twofile') if n not in files]
    if missing:
        print(f'{folder}: no module file of {", ".join(missing)}')
        return 1
    image = Image(path, files['hello'][3])
    image.start()
    samples.single_calls(check, image, files)
    print(f'function by function: {check.count} checks, {check.bad} bad')
    samples.whole_image(check, image.start, files)
    print(f'modhost on a {image.cpu}, {len(files)} modules: {check.count} checks, {check.bad} bad')
    return int(bool(check.bad))


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--cpu', choices=KINDS, default='cortex-m0', help='of the test firmware and its modules')
    p.add_argument('--out', help='directory for the files that are built; default: a temporary one')
    p.add_argument('--modhost', metavar='ELF', help='the image modhost of a board of the family emu_m0')
    p.add_argument('--modules', metavar='DIR', help='where the .kwm files of samples/modules are')
    a = p.parse_args()
    if bool(a.modhost) != bool(a.modules):
        p.error('--modhost and --modules go together')
    if a.modhost:
        return test_modhost(a.modhost, a.modules)
    if not shutil.which(CC):
        print('no ' + CC)
        return 77
    resource.setrlimit(resource.RLIMIT_CPU, (RUN_CPU, resource.RLIM_INFINITY))
    with tempfile.TemporaryDirectory(prefix='kwmodules-') as temporary:
        return test_own(a.cpu, a.out or temporary)


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""The devicetree step as the build runs it, without the build: for the tests dt.* and the pinned files.

  dt_run.py check   --dts FILE [--dts FILE]... -I DIR... [-b DIR]...
  dt_run.py compile --dts FILE [--dts FILE]... -I DIR... [-b DIR]... [--image NAME] [--modules A,B]
                    --cc 'NAME|COMPILER|FLAGS'...

check:   kwdtgen.py check accepts the board.
compile: the generated C file compiles without a warning with every compiler given: with the driver model, without it, and once
         more with a data cache, where the memory that is reserved for loadable drivers has to be aligned to its lines.
Exit status: 0 good, 1 bad, 77 a compiler is missing."""
import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TOOL = [sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwdtgen.py')]
WARN = ('-std=c11 -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wundef -ffreestanding -fno-common -fdata-sections -Os').split()
LIMIT = 60          # seconds for one command; each needs less than one
                    # 명령 하나의 제한 시간(초)이다. 각각 1초가 채 안 걸린다.


def run(cmd):
    """(exit status, output). The command runs in a process group of its own, which ends as a whole at the time limit."""
    with subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace',
                          start_new_session=True) as child:
        try:
            out, _ = child.communicate(timeout=LIMIT)
        except BaseException:
            os.killpg(child.pid, signal.SIGKILL)
            raise
    return child.returncode, out


def must(cmd):
    status, out = run(cmd)
    if status:
        raise SystemExit('%s\n%s' % (' '.join(cmd), out))
    return out


def compiler():
    """Any C compiler will do as the preprocessor."""
    return next((c for c in (os.environ.get('CC'), 'cc', 'gcc', 'clang', 'arm-none-eabi-gcc') if c and shutil.which(c)), None)


def search_path(socs, boards=(), root=ROOT, more=()):
    """The directories in which cmake/kw_dts.cmake looks. socs, boards: names or directories, the derivative first."""
    path = [os.path.join(root, 'dts', 'common'), os.path.join(root, 'include')]
    path += [n if os.path.isabs(n) else os.path.join(root, kind, n) for kind, names in (('soc', socs), ('boards', boards)) for n in names]
    for top in (root, *more):
        path += [os.path.join(top, 'soc'), os.path.join(top, 'boards')]
    return path


def preprocess(out, files, search, cc=None):
    """Writes <out>/board.dts.pre from the board file and its overlays."""
    os.makedirs(out, exist_ok=True)
    source, result = os.path.join(out, 'board.dts.in'), os.path.join(out, 'board.dts.pre')
    with open(source, 'w', encoding='utf-8') as f:
        f.write(''.join('#include "%s"\n' % os.path.abspath(name) for name in files))
    must([cc or compiler(), '-E', '-x', 'assembler-with-cpp', '-nostdinc', '-undef', '-D__DTS__', *('-I' + d for d in search),
          '-o', result, source])
    return result


def generate(out, files, search, *args, bindings=(), root=ROOT, name=None, cc=None):
    """The files of one image in <out>. Returns the parsed devicetree_generated.json."""
    pre = preprocess(out, files, search, cc)
    must([*TOOL, 'board', pre, *('-b' + b for b in (os.path.join(root, 'dts', 'bindings'), *bindings)), '--source-dir', root,
          '--name', name or os.path.abspath(files[0]), '-o', out, *args])
    with open(os.path.join(out, 'devicetree_generated.json'), encoding='utf-8') as f:
        return json.load(f)


def headers(out, bindings=(), root=ROOT):
    """kw/class.h and kw/dtcfg/*.h below <out>."""
    must([*TOOL, 'bindings', *('-b' + b for b in (os.path.join(root, 'dts', 'bindings'), *bindings)), '--source-dir', root, '-o', out])
    return out


def compile_generated(out, include, cc, flags, drivers=(), root=ROOT):
    """Compiles <out>/devicetree_generated.c; an error ends the test."""
    with open(os.path.join(out, 'devicetree_generated.json'), encoding='utf-8') as f:
        waiting = [d['name'] for d in json.load(f)['devices'] if d['loadable']]
    source = os.path.join(out, 'devicetree_generated.c')
    # The headers of drivers reach kw_arch_cpu.h of the architecture that is compiled for, and that a kw_soc.h: any will do.
    # 드라이버 헤더가 대상 아키텍처의 kw_arch_cpu.h를 포함하고 그 파일이 kw_soc.h를 포함한다. 어느 kw_soc.h든 된다.
    words = ' '.join([cc, *flags])
    arch, soc = ('riscv', 'kwref_rv32') if 'riscv' in words else ('arm', 'kwref_arm') if '-mcpu=cortex' in words else ('sim', 'sim')
    dirs = [out, include, *(os.path.join(root, d) for d in ('include', 'arch/%s/include' % arch, 'soc/' + soc, 'drivers')), *drivers]
    base = [cc, *WARN, *flags, *('-I' + d for d in dirs), '-include', 'kw/kw_config.h', '-DKW_CFG_NUM_CORES=1']
    if arch == 'arm':                                   # no macro of the compiler tells a Cortex-M7 from a Cortex-M4
                                                        # 컴파일러 매크로로는 Cortex-M7과 Cortex-M4를 구분할 수 없다.
        cpu = re.search(r'-mcpu=cortex-(\w+)', words).group(1).upper().replace('PLUS', 'P')
        base.append('-DKW_CPU_KIND=KW_CPU_KIND_C%s%s' % (cpu, 'F' if '-mfloat-abi=hard' in words else ''))
    for value in (1, 0):
        must([*base, '-DKW_CFG_DRIVER_MODEL=%d' % value, '-c', source, '-o', os.path.join(out, 'generated%d.o' % value)])
    test = os.path.join(out, 'aligned.c')
    with open(source, encoding='utf-8') as f:
        text = f.read()
    with open(test, 'w', encoding='utf-8') as f:
        f.write('#include "devicetree_generated.c"\n' + ''.join(
            '_Static_assert(__alignof__(%s_data) == 32, "%s_data is not aligned to a cache line");\n' % (n, n)
            for n in waiting if '%s_data[' % n in text))
    must([*base, '-DKW_CFG_DMA_CACHE_LINE=32', '-c', test, '-o', os.path.join(out, 'aligned.o')])


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('what', choices=('check', 'compile'))
    p.add_argument('--dts', action='append', required=True)
    p.add_argument('-I', dest='search', action='append', default=[])
    p.add_argument('-b', dest='bindings', action='append', default=[])
    p.add_argument('--image', default='firmware')
    p.add_argument('--modules', default='')
    p.add_argument('--cc', action='append', default=[])
    a = p.parse_args()
    with tempfile.TemporaryDirectory(prefix='kwdt-') as d:
        if a.what == 'check':
            pre = preprocess(d, a.dts, a.search)
            must([*TOOL, 'check', pre, *('-b' + b for b in (os.path.join(ROOT, 'dts', 'bindings'), *a.bindings)), '--source-dir', ROOT])
            return 0
        more = ['--modules', a.modules] if a.modules else []
        found = generate(d, a.dts, a.search, '--image', a.image, *more, bindings=a.bindings)
        include, missing = headers(os.path.join(d, 'include'), a.bindings), False
        for item in a.cc:
            name, cc, flags = item.split('|')
            if not shutil.which(cc):
                print('%s: no compiler %s' % (name, cc or '(not found)'))
                missing = True
                continue
            compile_generated(d, include, cc, flags.split())
            print('%s: %d devices compiled' % (name, len(found['devices'])))
    return 77 if missing else 0


if __name__ == '__main__':
    sys.exit(main())

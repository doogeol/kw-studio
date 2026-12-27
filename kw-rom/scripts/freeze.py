#!/usr/bin/env python3
"""kw-rom: makes the ROM for a mask, and shows later that it can still be made bit for bit.

usage: freeze.py make BOARD [--toolchain-archive FILE] [--trial DIR]
       freeze.py verify DIR

make    builds the ROM twice, in two new directories of different path length, and refuses when rom.bin, any section of
        rom.elf or a file made from the devicetree differs. Writes release/<soc>-v<ROM version>/ with rom.bin, rom.elf, rom.map,
        rom.lst, the files made from the devicetree in gen/, and MANIFEST.txt (SHA-256 of the ROM, of every source file that
        went into it and of the tools; the command lines; the commit) and adds one line to doc/FROZEN.md.
        It needs git: this folder must be in a git checkout and everything in it must be committed, because a release
        names the commit it was made from. The program only asks git (rev-parse, status, ls-files); it never commits.
--trial does the same into DIR, which must not exist, without git and without doc/FROZEN.md: for a look before the tape-out.
verify  makes the ROM of DIR/MANIFEST.txt again from the present sources and compares: first the files made from the
        devicetree, then rom.bin. When the ROM differs it lists the source files and tools that differ from the manifest and ends
        with exit code 1.

--toolchain-archive names the file the compiler was installed from; its hash goes into the manifest. Keep that file, and
a machine that runs it, with the data of the mask."""
import argparse
import hashlib
import os
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile

import runner
from runner import Failed, run

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RESULTS = ('rom.bin', 'rom.elf', 'rom.map', 'rom.lst')
GENERATED = ('devicetree_facts.h', 'devicetree_generated.h', 'devicetree_generated.c', 'devicetree_generated.cmake')
TITLE = 'kw-rom release manifest, format 1'
TEST_CHIPS = range(0x4B70, 0x4B80)                  # contract 9.2: never a real part
                                                    # 규약 9.2에 따라 실제 부품에는 사용하지 않는다
NEEDS_GIT = '''a release names the commit it was made from. For this step
  - git must be installed, and this folder (%s) must be inside a git checkout;
  - every file of the folder must be committed. You commit; this program never does.
"freeze.py make BOARD --trial DIR" builds without git; its result is no release.'''


def sha256(path):
    with open(path, 'rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest() if hasattr(hashlib, 'file_digest') \
            else hashlib.sha256(f.read()).hexdigest()


def environment():
    """Only what programs need to be found: variables such as CFLAGS would change the ROM."""
    keep = {n: os.environ[n] for n in ('PATH', 'HOME', 'TMPDIR') if n in os.environ}
    return {**keep, 'LC_ALL': 'C', 'PYTHONDONTWRITEBYTECODE': '1'}


# ---- git -------------------------------------------------------------------------------------------------------------
# git 관련 처리

def git(*arguments):
    try:
        done = subprocess.run(['git', '--no-optional-locks', '-C', ROOT, *arguments], capture_output=True, text=True,
                              timeout=600)
    except FileNotFoundError:
        raise Failed('git is not installed: ' + NEEDS_GIT % ROOT) from None
    if done.returncode:
        raise Failed('git %s: %s\n%s' % (arguments[0], done.stderr.strip().split('\n')[0], NEEDS_GIT % ROOT))
    return done.stdout


def commit_id():
    """The commit of a checkout in which this folder has no change and no unknown file."""
    commit = git('rev-parse', '--verify', 'HEAD').strip()
    check_tracked(['CMakeLists.txt'])               # a folder that git ignores has no changes either
                                                    # git이 무시하는 폴더도 변경 사항이 없는 것으로 본다
    changes = git('status', '--porcelain', '--untracked-files=all', '--', '.').splitlines()
    if changes:
        raise Failed('this folder has %d uncommitted changes, first %s\n%s' % (len(changes), changes[0].strip(),
                                                                              NEEDS_GIT % ROOT))
    return commit


def check_tracked(files):
    """A source file that git ignores would not be in the commit although status shows no change."""
    missing = sorted(set(files) - set(git('ls-files', '--', '.').splitlines()))
    if missing:
        raise Failed('not in the commit: %s\n%s' % (', '.join(missing), NEEDS_GIT % ROOT))


# ---- build -----------------------------------------------------------------------------------------------------------
# 빌드

class Build:
    """One build for a board in a copy of the project below `place`: configured here, made by build()."""

    def __init__(self, place, board):
        self.place = place = os.path.realpath(place)        # the compiler records real paths; the maps of its flags must match
                                                            # 컴파일러가 실제 경로를 기록하므로 플래그의 경로 매핑과 맞아야 한다
        self.source, self.binary = os.path.join(place, 'kw-rom'), os.path.join(place, 'out')
        runner.copy_project(ROOT, self.source)
        generator = 'Unix Makefiles' if shutil.which('make') else 'Ninja'
        log = run(['cmake', '-S', self.source, '-B', self.binary, '-G', generator, '-DKW_BOARD=' + board,
                   '-DCMAKE_TOOLCHAIN_FILE=' + os.path.join(self.source, 'cmake', 'toolchain', 'arm-none-eabi.cmake')], place,
                  env=environment())
        self.soc = re.search(r'^-- kw-rom: board \S+, SoC (\S+),', log, flags=re.M)[1]
        self.tree = [shlex.split(line) for line in self.result('gen/commands.txt').decode().splitlines()]

    def build(self):
        log = run(['cmake', '--build', self.binary, '--target', 'rom_bin', '--verbose', '-j', '1'], self.place,
                  env=environment())
        self.steps = self.commands(log)
        compilers = {s[0] for s in self.steps if '-c' in s and s[0].endswith('gcc')}
        if len(compilers) != 1:
            raise Failed('cannot find the compiler in the output of the build')
        self.compiler = compilers.pop()
        return self

    @staticmethod
    def commands(log):
        """The calls of compiler, binutils and romfix.py, in the order of the build, as lists of words."""
        steps = []
        for line in log.splitlines():
            for part in re.sub(r'^\[\d+/\d+\] ', '', line).split(' && '):
                try:
                    words = shlex.split(part)
                except ValueError:                  # not a command
                                                    # 명령이 아니다
                    continue
                if words[:2] and words[0].endswith('cmake') and words[1:3] == ['-E', 'env']:
                    words = words[4:]
                if words and ('arm-none-eabi-' in os.path.basename(words[0]) or
                              any(os.path.basename(w) == 'romfix.py' for w in words[:3])):
                    steps.append(words)
        return steps

    def shown(self, words):
        """A command without the paths of this computer."""
        text = shlex.join(words).replace(self.source, '.').replace(self.binary, 'build')
        text = text.replace(os.path.dirname(self.compiler) + os.sep, '')
        return re.sub(r'^\S*python[\d.]*(?= )', 'python3', text)

    def inputs(self):
        """The files of the project that went into rom.bin: what the compiler read, the devicetree with all that turns it into
        code, and the files of the build. The devicetree is read when the build is configured: the compiler never names it."""
        found = {'CMakeLists.txt', 'scripts/romfix.py', 'scripts/kwdtgen.py'}
        for top in ('cmake', 'dts/bindings'):
            for folder, _, names in os.walk(os.path.join(self.source, top)):
                found |= {os.path.relpath(os.path.join(folder, n), self.source) for n in names}
        lists = self.result('gen/devicetree_generated.cmake').decode()
        found |= set(re.search(r'^set\(KW_DT_INPUTS (.*)\)$', lists, flags=re.M)[1].split())
        for word in self.tree[0]:                   # every level of SoC and board is a directory of the include path
                                                    # SoC와 보드의 모든 단계가 포함 경로의 디렉터리다
            level = re.fullmatch(re.escape('-I' + self.source + os.sep) + r'((soc|board)s?/\w+)', word)
            if level:
                found.add('%s/%s.cmake' % level.groups())
        for words in self.steps:
            if words[0] != self.compiler or not ('-c' in words or '-E' in words):
                continue
            words = [w for i, w in enumerate(words) if w not in ('-c', '-E', '-P', '-MD', '-MMD', '-o', '-MT', '-MF', '-MQ')
                     and (i == 0 or words[i - 1] not in ('-o', '-MT', '-MF', '-MQ'))]
            rule = run(words[:1] + ['-M'] + words[1:], self.binary, env=environment())
            for path in shlex.split(rule.replace('\\\n', ' ').split(':', 1)[1]):
                path = os.path.realpath(os.path.join(self.binary, path))
                if path.startswith(os.path.realpath(self.source) + os.sep):
                    found.add(os.path.relpath(path, os.path.realpath(self.source)))
        return {path: sha256(os.path.join(self.source, path)) for path in sorted(found)}

    def tools(self):
        """name -> (SHA-256, first line of its version)"""
        result = {}
        for name in ('cc1', 'as', 'ld', 'objcopy'):
            path = run([self.compiler, '-print-prog-name=' + name], self.binary).strip()
            path = shutil.which(path) or path
            asked = self.compiler if name == 'cc1' else path        # cc1 does not tell its version; the driver does
                # cc1은 버전을 알려 주지 않지만 드라이버는 알려 준다
            result[name] = sha256(path), run([asked, '--version'], self.binary).splitlines()[0]
        return result

    def result(self, name):
        with open(os.path.join(self.binary, name), 'rb') as f:
            return f.read()


def sections(elf):
    """name#number -> contents of every section of a 32-bit ELF file, its header and its section headers"""
    offset, = struct.unpack_from('<I', elf, 32)
    size, count, names = struct.unpack_from('<3H', elf, 46)
    heads = [struct.unpack_from('<10I', elf, offset + i * size) for i in range(count)]
    strings = heads[names][4]
    found = {'ELF header': elf[:52], 'section headers': elf[offset:offset + size * count]}
    for i, h in enumerate(heads):
        name = elf[strings + h[0]:elf.index(b'\0', strings + h[0])].decode()
        found['%s#%d' % (name, i)] = elf[h[4]:h[4] + h[5]] if h[1] != 8 else b''
    return found


def compare(one, two):
    """Refuses two builds that are not the same."""
    if one.result('rom.bin') != two.result('rom.bin'):
        raise Failed('two builds of the same sources give different rom.bin')
    a, b = sections(one.result('rom.elf')), sections(two.result('rom.elf'))
    differ = [n for n in {**a, **b} if a.get(n) != b.get(n)]
    differ += [n for n in GENERATED if one.result('gen/' + n) != two.result('gen/' + n)]
    if differ:
        raise Failed('two builds of the same sources differ in these sections of rom.elf or generated files: '
                     + ', '.join(differ))


# ---- manifest --------------------------------------------------------------------------------------------------------
# 매니페스트

def manifest_text(build, board, commit, archive):
    rom = build.result('rom.bin')
    _, identity, size, _ = struct.unpack('<4I', rom[-16:])              # the end record: subsys/boot/rom_main.c
        # 끝 레코드는 subsys/boot/rom_main.c에 있다
    inputs = build.inputs()
    lines = [TITLE, '', 'chip       ' + build.soc, 'board      ' + board, 'chip-id    0x%04X' % (identity >> 16),
             'version    %d' % (identity & 0xFFFF), 'size       %d' % size, 'commit     ' + commit,
             'rom.bin    ' + hashlib.sha256(rom).hexdigest(), '']
    lines += ['file       %s  %s' % (digest, path) for path, digest in inputs.items()] + ['']
    lines += ['tool       %s  %s  %s' % (digest, name, version) for name, (digest, version) in build.tools().items()]
    lines += ['archive    ' + ('%s  %s' % (sha256(archive), os.path.basename(archive)) if archive else 'not given'), '']
    lines += ['placeholder ' + p for p in placeholders(inputs)]
    lines += ['command    ' + build.shown(words) for words in build.tree + build.steps]
    return '\n'.join(lines) + '\n'


def placeholders(inputs):
    """Source files whose head comment says that they hold invented numbers or registers."""
    found = []
    for path in inputs:
        if path.startswith(('arch/', 'boards/', 'drivers/', 'soc/')):
            with open(os.path.join(ROOT, path), encoding='utf-8') as f:
                if 'PLACEHOLDER' in ''.join(f.readlines()[:5]):
                    found.append(path)
    return found


def read_manifest(directory):
    with open(os.path.join(directory, 'MANIFEST.txt'), encoding='utf-8') as f:
        lines = f.read().splitlines()
    if lines[:1] != [TITLE]:
        raise Failed('%s: not a manifest of this program' % directory)
    m = {'file': {}, 'tool': {}}
    for line in lines[1:]:
        key, _, rest = line.partition(' ')
        rest = rest.strip()
        if key in m:
            digest, name = rest.split('  ')[:2]
            m[key][name] = digest
        elif key in ('chip', 'board', 'version', 'commit', 'rom.bin'):
            m[key] = rest
    return m


def differences(recorded, present, kind):
    lines = []
    for name in sorted(set(recorded) | set(present)):
        if name not in present:
            lines.append('%s %s: no longer part of the build' % (kind, name))
        elif name not in recorded:
            lines.append('%s %s: new' % (kind, name))
        elif recorded[name] != present[name]:
            lines.append('%s %s: changed' % (kind, name))
    return lines


# ---- the two commands ------------------------------------------------------------------------------------------------
# 두 명령

def make(a):
    commit = 'none: a trial, not a release' if a.trial else commit_id()
    if a.toolchain_archive and not os.path.isfile(a.toolchain_archive):
        raise Failed('no such file: ' + a.toolchain_archive)
    with tempfile.TemporaryDirectory(prefix='kw-rom-') as tmp:
        places = [os.path.join(tmp, name) for name in ('a', 'a-second-place-with-a-much-longer-name')]
        for place in places:
            os.mkdir(place)
        first = Build(places[0], a.board).build()
        rom = first.result('rom.bin')
        _, identity, _, _ = struct.unpack('<4I', rom[-16:])
        chip_id, version = identity >> 16, identity & 0xFFFF
        target = os.path.abspath(a.trial) if a.trial else os.path.join(ROOT, 'release', '%s-v%d' % (first.soc, version))
        register = os.path.join(ROOT, 'doc', 'FROZEN.md')
        if not a.trial:
            check_tracked(first.inputs())
            if chip_id in TEST_CHIPS:
                raise Failed('chip id 0x%04X belongs to a test chip: contract 9.2 gives it no mask. Use --trial' % chip_id)
            with open(register, encoding='utf-8') as f:
                if re.search(r'^\|[^|]*\|[^|]*\|\s*%d\s*\|' % version, f.read(), flags=re.M):
                    raise Failed('ROM version %d is in doc/FROZEN.md already: every mask, of whichever chip, takes the '
                                 'next number (kw,rom-version in soc.dtsi)' % version)
        if os.path.exists(target):
            raise Failed('%s exists already; a frozen ROM is never replaced' % target)
        compare(first, Build(places[1], a.board).build())
        text = manifest_text(first, a.board, commit, a.toolchain_archive)
        os.makedirs(os.path.join(target, 'gen'))
        for name in RESULTS + tuple('gen/' + n for n in GENERATED):
            shutil.copyfile(os.path.join(first.binary, name), os.path.join(target, name))
        with open(os.path.join(target, 'MANIFEST.txt'), 'w', encoding='utf-8') as f:
            f.write(text)
        digest = hashlib.sha256(rom).hexdigest()
        if not a.trial:
            compiler = first.tools()['cc1'][1]
            with open(register, 'a', encoding='utf-8') as f:
                f.write('| %s | 0x%04X | %d | %s | `%s` | %s |\n' % (first.soc, chip_id, version, a.board, digest, compiler))
    print('two builds are identical: rom.bin %d bytes, SHA-256 %s' % (len(rom), digest))
    print('written: %s%s' % (target, '' if a.trial else ' and a line in doc/FROZEN.md: commit both'))
    invented = [line.split()[1] for line in text.splitlines() if line.startswith('placeholder ')]
    if invented:
        print('WARNING: not fit for a mask: PLACEHOLDER in ' + ', '.join(invented))
    if not a.toolchain_archive:
        print('note: no --toolchain-archive: the manifest cannot tell where the compiler came from')


def verify(a):
    m = read_manifest(a.directory)
    stored = os.path.join(a.directory, 'rom.bin')
    if sha256(stored) != m['rom.bin']:
        raise Failed('%s is not the ROM of its manifest: the release itself was changed' % stored)
    present = {p: sha256(os.path.join(ROOT, p)) for p in m['file'] if os.path.isfile(os.path.join(ROOT, p))}
    digest, tools, problem, texts = None, m['tool'], '', []
    with tempfile.TemporaryDirectory(prefix='kw-rom-') as tmp:
        try:
            build = Build(tmp, m['board'])
            for name in GENERATED:
                with open(os.path.join(a.directory, 'gen', name), 'rb') as f:
                    if f.read() != build.result('gen/' + name):
                        texts.append('gen/%s: the present devicetree and generator give another text' % name)
            build.build()
            digest = hashlib.sha256(build.result('rom.bin')).hexdigest()
            present, tools = build.inputs(), {name: t[0] for name, t in build.tools().items()}
        except Failed as error:
            problem = str(error)
    changes = texts + differences(m['file'], present, 'file') + differences(m['tool'], tools, 'tool')
    if digest == m['rom.bin']:
        print('identical: the present sources and tools give rom.bin %s' % digest)
        for line in changes:
            print('note: %s, without effect on the ROM' % line)
        return
    if problem:
        print(problem)
    print('DIFFERENT: %s says rom.bin %s, commit %s; the present sources and tools give %s' % (
        a.directory, m['rom.bin'], m['commit'], digest or 'no ROM'))
    print('\n'.join('  ' + c for c in changes) if changes else '  no source and no tool of the manifest differs')
    sys.exit(1)


def main():
    p = argparse.ArgumentParser(description='Makes the ROM for a mask, or makes it again and compares.')
    commands = p.add_subparsers(dest='command', required=True)
    m = commands.add_parser('make', help='build twice, compare, write release/<soc>-v<version>/')
    m.add_argument('board')
    m.add_argument('--toolchain-archive', metavar='FILE', help='the file the compiler was installed from')
    m.add_argument('--trial', metavar='DIR', help='write to DIR, without git and without doc/FROZEN.md: no release')
    v = commands.add_parser('verify', help='build the ROM of a manifest again and compare')
    v.add_argument('directory')
    a = p.parse_args()
    runner.stop_on_sigterm()
    try:
        make(a) if a.command == 'make' else verify(a)
    except (Failed, OSError) as error:
        sys.exit('freeze.py: %s' % error)


if __name__ == '__main__':
    main()

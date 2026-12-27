#!/usr/bin/env python3
"""The hand-written documents against the tree: names of the code, options, targets, presets, files, links and copied sources.
A document that names something that does not exist sends its reader the wrong way, and nothing else notices it."""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import textwrap
import unittest

from tooltest import ROOT, SCRIPTS

GENERATED = ('doc/SIZES.md', 'doc/OPTIONS.md', 'doc/COMMANDS.md', 'doc/generated')
TEXT = ('.c', '.h', '.S', '.py', '.cmake', '.txt', '.in', '.ld', '.dts', '.dtsi', '.json', '.yaml', '.conf', '')
# Made-up names of the examples that are not written down as code in the same document.
# 같은 문서에 코드로 적지 않은 예제용 가상 이름이다.
CC = 'arm-none-eabi-gcc'
# What the C examples of README.md leave to their reader, in front of all of them.
# README.md의 모든 C 예제 앞에 붙일 내용이다. 독자가 직접 준비하도록 남긴 부분이다.
AROUND = '''#include <string.h>
#include <kw/device.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_fault.h>
#include <kw/kw_fs.h>
#include <kw/kw_fw.h>
#include <kw/kw_shell.h>
#include <kw/kw_work.h>
#include "modhost.h"
'''
# Names that one example uses and does not declare: {a name in the example: declarations}.
# 예제가 선언하지 않고 쓰는 이름을 {예제의 이름: 선언}으로 둔다.
MISSING = {
    'rx_queue': 'extern kw_msgq_t rx_queue; extern kw_sem_t stop_sem; extern int msg;',
    'ctrl_main': 'extern void ctrl_main(void *arg);',
    'kw_thread_migrate(': 'extern kw_thread_t t;',
    'my_init': 'extern const demo_ops_t ops;',
    'arena': 'extern uint8_t arena[8192], file[64]; extern uint32_t size; extern int argc, code; extern char **argv; '
             'extern kw_mod_status_t status[8]; extern kw_fs_t fs; '
             'extern void report(void *ctx, const char *path, int error, uint32_t key);',
    'spi_cs': '#include <kw/spinor.h>\nextern void spi_cs(void *ctx, int on); '
              'extern void spi_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, uint32_t len); extern int spi1, cfg;',
    'kw_fault_hook': 'extern void uart_putc(void *ctx, char c);',
}
INCLUDED = {'my_init': 'kw/kw_module.h', 'arena': 'kw/kw_module.h'}       # headers that the text around the example names
    # 예제 주변 설명에서 언급한 헤더
ONLY_SHOWN = ('doc/trigger.md',)
EXAMPLES = r'KW_CLASS_DIGEST|KW_DRIVERS_DIGEST_H|kw_digest_\w+|KW_DTCFG_\w+|KW_DT_\w+'         # KW_DT_: made by the generator
    # KW_DT_는 생성기가 만든다.


def files():
    for folder, folders, names in os.walk(ROOT):
        folders[:] = [d for d in folders if d not in ('__pycache__', '.git', 'third_party') and not (d == 'build' and folder == ROOT)]
        for name in names:
            path = os.path.join(folder, name)
            yield os.path.relpath(path, ROOT), path


def read(path):
    with open(path, encoding='utf-8', errors='replace') as f:
        return f.read()


def pieces(block):
    """A C example in declarations, functions and statements: a piece ends outside all brackets with a ";" or a "}", or is a
    line of the preprocessor."""
    out, piece = [], ''
    for line in block.splitlines():
        piece += line + '\n'
        code = re.sub(r"/\*.*?\*/|\"(?:\\\\.|[^\"])*\"|'(?:\\\\.|[^'])*'", ' ', piece, flags=re.S).rstrip()
        if code.endswith((';', '}')) and all(code.count(a) == code.count(b) for a, b in ('()', '{}', '[]')) or line.startswith('#'):
            out.append(piece)
            piece = ''
    return [*out, piece] if piece.strip() else out


class Documents(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.docs, cls.words, cls.build = {}, set(), []
        for name, path in files():
            if name.endswith('.md'):
                if not name.startswith(GENERATED):
                    cls.docs[name] = read(path)
            elif os.path.splitext(name)[1] in TEXT and name != os.path.relpath(__file__, ROOT):
                text = read(path)
                cls.words.update(re.findall(r'[A-Za-z_]\w*', text))
                if name.endswith(('CMakeLists.txt', '.cmake')):
                    cls.build.append(text)
        # every "kw_mutex_" of kw_mutex_lock: a document may name a family of functions by what they share
        # kw_mutex_lock의 "kw_mutex_"처럼 문서에서는 공통 부분으로 함수 계열을 가리킬 수 있다.
        cls.starts = {w[:m.end()] for w in cls.words if w[:3].lower() == 'kw_' for m in re.finditer('_', w)}
        cls.build = '\n'.join(cls.build)

    def each(self, pattern, group=0):
        """(place, match) of a pattern in every document."""
        for name, text in self.docs.items():
            for m in re.finditer(pattern, text):
                yield f'{name}:{text.count(chr(10), 0, m.start()) + 1}: {m.group(group)}', m

    def check(self, bad):
        self.assertEqual(sorted(set(bad)), [], 'in no source of this tree')

    def test_documents_were_found(self):
        self.assertGreater(len(self.docs), 10)
        self.assertIn('README.md', self.docs)

    def test_names_of_the_code(self):
        """Functions, macros and options. `kw_sem_` and `kw_fifo` stand for all names that begin so."""
        options = set(re.findall(r'@kwopt (KW_CFG_\w+)', read(os.path.join(ROOT, 'include', 'kw', 'kw_config.h'))))
        options |= {'KW_CFG_X'} | {w[:m.end()] for w in options for m in re.finditer('_', w)}
        bad = []
        for place, m in self.each(r'(?<![\w<>./-])(?:(?:kw|KW)_\w+|\w+_(?:IRQ)?Handler\b)'):
            word = m.group()
            if word.startswith('KW_CFG_') and word not in options:                  # a test may name one that does not exist
                # 테스트에서는 존재하지 않는 이름을 쓸 수도 있다.
                bad.append(place)
                continue
            if word in self.words or word in self.starts or word + '_' in self.starts or re.fullmatch(EXAMPLES, word):
                continue
            if word.startswith('KW_SOC_') and re.search(rf'#define {word}\b', m.string):          # the header of an example
                # 예제의 헤더
                continue
            if any(w.startswith(word) for w in self.words) and m.string[m.end():m.end() + 1] == '*':           # kw_reg_poll*()
                # kw_reg_poll*() 계열 함수
                continue
            bad.append(place)
        self.check(bad)

    def test_targets_and_presets(self):
        targets = set(re.findall(r'add_custom_target\((\w[\w-]*)', self.build)) | {'all', 'clean', 'test'}
        words = '\n'.join((self.build, *self.docs.values()))          # an example may build what it has shown how to add
            # 예제에서 추가 방법을 보여 준 대상을 직접 빌드할 수 있다.
        images = set(re.findall(r'(?:kw_add_image|kw_add_module)\((\w+)', words))
        areas = set(re.findall(r'kw_add_host_test\((\w+)', self.build))
        presets = {p['name'] for p in json.loads(read(os.path.join(ROOT, 'CMakePresets.json')))['configurePresets']}
        bad, count = [], 0
        for place, m in self.each(r'--(?:target|preset)((?:[ =][a-z]\w*(?:[-.]\w+)*)+)'):
            for word in re.split('[ =]', m.group(1).strip()):
                count += 1
                test = re.fullmatch(r't_(\w+)_\w+', word)
                if m.group().startswith('--preset'):
                    good = word in presets
                else:
                    good = word in targets or word.removesuffix('.sdk') in images or test and test.group(1) in areas or self.of_a_list(word)
                if not good:
                    bad.append(f'{place} ({word})')
        self.assertGreater(count, 20)
        self.check(bad)

    def of_a_list(self, word):
        """drvmod_1 of kw_add_module(drvmod_${n} ...) or kw_add_image(${name} ...): the word or its stem is in a build file."""
        return re.search(rf'(?<![\w-]){re.escape(word)}(?![\w-])|(?<![\w-]){re.escape(word.rpartition("_")[0] or word)}_\$', self.build)

    def test_tables(self):
        """A row without a header and a line of dashes in front of it is shown as plain text with bars."""
        bad, count = [], 0
        for name, text in self.docs.items():
            code, before = False, []
            for n, line in enumerate(text.split('\n'), 1):
                code ^= line.lstrip().startswith('```')
                if code or not line.startswith('|'):
                    if len(before) == 1:
                        bad.append(f'{name}:{n - 1}: {before[0][:60]}')
                    before = []
                    continue
                before.append(line)
                count += 1
                if len(before) == 2 and not re.fullmatch(r'[|:\- ]+', line):
                    bad.append(f'{name}:{n - 1}: {before[0][:60]}')
        self.assertGreater(count, 300)
        self.check(bad)

    def test_tables_of_targets(self):
        """The first column of every table with the head "target"."""
        targets = set(re.findall(r'add_custom_target\((\w[\w-]*)', self.build)) | {'all', 'clean', 'test'}
        bad, count = [], 0
        for name, text in self.docs.items():
            for table in re.findall(r'(?m)^\| 타깃 \|.*\n\|[-| ]+\n((?:\|.*\n)+)', text):
                for row in table.splitlines():
                    for word in re.findall(r'`([^`]+)`', row.split('|')[1]):
                        count += 1
                        if '<' not in word and word not in targets and not self.of_a_list(word):
                            bad.append(f'{name}: {word}')
        self.assertGreater(count, 20)
        self.check(bad)

    def test_commands_of_kw(self):
        r = subprocess.run([sys.executable, '-B', os.path.join(SCRIPTS, 'kw'), '--help'], capture_output=True, encoding='utf-8', timeout=60)
        commands = {}
        for first, second in re.findall(r'(?m)^  ([a-z]+)(?: ([a-z]+))?  +\S', r.stdout):
            commands.setdefault(first, set()).add(second)
        self.assertIn('build', commands)
        bad, count = [], 0
        for place, m in self.each(r'(?:scripts/|[`$] ?)kw((?: --?\w+(?: \.*/\S+)?)*) ([a-z]\w*)(?: ([a-z]\w*))?'):
            count += 1
            if m[2] not in commands or '' not in commands[m[2]] and m[3] not in commands[m[2]]:
                bad.append(place)
        self.assertGreater(count, 10)
        self.check(bad)

    @unittest.skipUnless(shutil.which(CC), f'needs {CC}')
    def test_examples_of_the_readme(self):
        """The C examples compile with the warnings of the tree: what a line at the left edge calls or assigns goes into a function."""
        blocks = re.findall(r'(?ms)^```c\n(.*?)^```', self.docs['README.md'])
        self.assertGreater(len(blocks), 10)
        folder = tempfile.mkdtemp(prefix='kwreadme')
        self.addCleanup(shutil.rmtree, folder)
        include = ('include', 'arch/arm/include', 'lib/libc/include', 'soc/kwref_arm', 'soc', 'samples/modhost', 'third_party/littlefs')
        flags = ['-mcpu=cortex-m3', '-mthumb', '-std=c11', '-Os', '-ffreestanding', '-fsyntax-only', '-Wall', '-Wextra', '-Werror', '-Wshadow',
                 '-Wstrict-prototypes', '-Wno-unused', '-Wno-return-type', '-DKW_CPU_KIND=KW_CPU_KIND_CM3', '-DKW_CFG_NUM_CORES=4', '-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK',
                 *(f'-DKW_CFG_{n}=1' for n in ('MODULES', 'SHELL', 'FS', 'FW', 'WORKQ')), '-include', 'kw/kw_config.h',
                 *(f'-I{ROOT}/{d}' for d in include)]
        for n, block in enumerate(blocks, 1):
            module = 'KW_MODULE(' in block
            headers = AROUND + ''.join(f'#include "{h}"\n' for name, h in INCLUDED.items() if name in block)
            if '#include' in block:                             # it says itself what it needs
                                                                # 필요한 내용을 자체적으로 명시한다.
                headers = ''
            outside, inside = [], []
            for piece in pieces(block):
                call = re.match(r'(?:/\*.*?\*/\s*)*(?:kw_\w+\(|if \()', piece.lstrip(), re.S)
                (inside if call else outside).append(piece.replace('...', ''))
            missing = [text for name, text in MISSING.items() if name in block]
            source = '\n'.join([headers, *(x for x in outside if x.startswith('#include')), *missing,
                                *(x for x in outside if not x.startswith('#include')), 'void example(void);', 'void example(void)', '{', *inside, '}', ''])
            path = os.path.join(folder, f'example{n}.c')
            with open(path, 'w', encoding='utf-8') as f:
                f.write(source)
            with self.subTest(block.split('\n', 1)[0]):
                r = subprocess.run([CC, *flags, *(['-DKW_MODULE_BUILD=1'] if module else []), path], capture_output=True, encoding='utf-8', timeout=60)
                self.assertEqual(r.returncode, 0, r.stderr[:1500])

    def test_paths(self):
        bad = [place for place, m in self.each(
            r'`((?:arch|boards|cmake|doc|drivers|dts|include|kernel|lib|samples|scripts|soc|subsys|tests)/[\w./-]*\w/?)`', 1)
            if not os.path.exists(os.path.join(ROOT, m.group(1)))]
        self.check(bad)

    def test_links(self):
        def anchors(text):
            plain = re.sub(r'(?ms)^```.*?^```', '', text)
            return {re.sub(r'[^\w\- ]', '', h.strip().lower()).replace(' ', '-') for h in re.findall(r'(?m)^#+ (.*)', plain)}
        bad = []
        for place, m in self.each(r'\]\(([^)#:\s]*)(?:#([^)\s]*))?\)'):
            name = place.partition(':')[0]
            target = os.path.normpath(os.path.join(ROOT, os.path.dirname(name), m.group(1))) if m.group(1) else os.path.join(ROOT, name)
            if not os.path.exists(target) or m.group(2) and m.group(2) not in anchors(read(target)):
                bad.append(place)
        self.check(bad)

    def test_copied_source(self):
        """doc/applications.md shows the whole of samples/native/hello.c: the same code, comments aside."""
        def code(text):
            return re.sub(r'/\*.*?\*/', '', text, flags=re.S).split()
        shown = re.search(r'`samples/native/hello.c`.*?```c\n(.*?)```', self.docs['doc/applications.md'], re.S)
        self.assertIsNotNone(shown)
        self.assertEqual(code(shown.group(1)), code(read(os.path.join(ROOT, 'samples/native/hello.c'))))

    def test_shown_regions(self):
        """`<!-- from FILE: REGION -->` in front of a block: it shows what stands in FILE, which a build compiles, between "doc:begin
        REGION" and "doc:end REGION". A guide of ONLY_SHOWN has no other block of source. No REGION: the whole file."""
        bad, count = [], 0
        for name, text in self.docs.items():
            for m in re.finditer(r'(?ms)^(?:<!-- from (\S+?)(?:: ([\w-]+))? -->\n)?```(\w*)\n(.*?)^```$', text):
                place = f'{name}:{text.count(chr(10), 0, m.start()) + 1}'
                if m[1] is None:
                    if name in ONLY_SHOWN and m[3] in ('c', 'cmake', 'dts', 'text'):
                        bad.append(f'{place}: a block of {m[3]} from nowhere')
                    continue
                count += 1
                path = os.path.join(ROOT, m[1])
                source = read(path) if os.path.exists(path) else ''
                if m[2] is not None:
                    region = re.findall(rf'(?ms)^[^\n]*doc:begin {re.escape(m[2])}\b[^\n]*\n(.*?)^[^\n]*doc:end {re.escape(m[2])}\b', source)
                    source = textwrap.dedent(region[0]) if len(region) == 1 else ''
                if source == '' or m[4] != source:
                    bad.append(f'{place}: is not {m[1]} {m[2] or ""}')
        self.assertGreater(count, 10)
        self.check(bad)

    def test_no_number_of_checks(self):
        """Every new check makes such a number wrong."""
        self.check([place for place, _ in self.each(r'\b\d[\d,]* checks\b')])


if __name__ == '__main__':
    unittest.main()

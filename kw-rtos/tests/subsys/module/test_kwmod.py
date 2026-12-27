"""Tests of scripts/kwmod.py: export lines, keys and tables, import stubs, module files, damaged input.

The Arm cases compile with arm-none-eabi-gcc and are skipped without it. The RISC-V cases work on ELF files written
here: they check how relocation records are classified, not what a compiler emits."""
import itertools
import json
import os
import random
import re
import resource
import shutil
import signal
import struct
import subprocess
import sys
import unittest
import zlib
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
from tooltest import ROOT, ToolTest                                  # noqa: E402

import kwelf                                                         # noqa: E402  (tooltest adds scripts/ to the path)
import kwmod                                                         # noqa: E402

CC = 'arm-none-eabi-gcc'
WARNINGS = ['-Wall', '-Wextra', '-Werror', '-Wshadow', '-Wstrict-prototypes']


def tree_text(name):
    with open(os.path.join(ROOT, name), encoding='utf-8') as f:
        return f.read()


# {kind: (macro, number)} of the header, {kind: compiler flags} of the build
# 헤더의 {종류: (매크로, 번호)}와 빌드의 {종류: 컴파일러 플래그}
NUMBERS = {m[3]: (m[1], int(m[2], 16)) for m in re.finditer(
    r'#define (KW_CPU_KIND_\w+)\s+(0x\w+)u\s+/\* (\S+) ', tree_text('include/kw/cpu_kind.h')) if m[1] != 'KW_CPU_KIND_NONE'}
FLAGS = {m[1]: m[2].split() for m in re.finditer(
    r'kw_cpu_row\((\S+)\s+ARCH arm .*?FLAGS (.*?)\s+ATTRS', tree_text('cmake/kw_cpu.cmake'), re.S)}
# Kinds whose build attributes are the same: their files differ only in the byte that --cpu gives.
# 빌드 속성이 같은 종류끼리는 --cpu로 지정한 바이트만 파일에서 다르다.
ALIKE = ({'cortex-m0', 'cortex-m0plus'}, {'cortex-m4', 'cortex-m7'})
MODULE_CFLAGS = ['-DKW_MODULE_BUILD=1', '-mlong-calls', '-mword-relocations', '-fno-common', '-fno-pic', '-fno-unwind-tables',
                 '-fno-asynchronous-unwind-tables', '-fno-function-sections', '-fno-data-sections']
VENEERS = ['-mno-long-calls']           # the form of the files that were made before a call was a literal and BLX
                                        # 호출을 리터럴과 BLX로 구성하기 전의 파일 형식


def lines_of(text, group='kernel'):
    """The C source with the export lines for text in the form that the tool has inside: line n stands for line n."""
    out = []
    for line in text.split('\n'):
        w = line.split('#')[0].split(None, 1)
        if not w:
            out.append('')
        elif w[0] == 'include':
            out.append(f'KW_EXPORT_HEADER({group}, "{w[1].strip()}");')
        elif w[0] in ('const', 'opaque', 'nofollow'):
            out.append(f'KW_EXPORT_RULE({group}, "{" ".join(w)}");')
        elif len(w) == 1:
            out.append(f'KW_EXPORT({group}, {w[0]});')
        else:
            target, attr = re.fullmatch(r'(?:=\s*(\S+))?\s*(.*)', w[1]).groups()
            out.append(f'KW_EXPORT_ATTR({group}, {w[0]}, {target or w[0]}, "{attr.strip()}");' if attr.strip() else
                       f'KW_EXPORT_AS({group}, {w[0]}, {target});')
    return '\n'.join(out)


def id_of(name, tag=''):
    return kwmod.id32(f'{name}\0{tag}'.encode()) | 1


def image_cflags(cpu):
    """What an image of one core is compiled with, as far as public headers and modules see it."""
    macro = NUMBERS[cpu][0] if cpu in NUMBERS else 'KW_CPU_KIND_CM4'
    return [*FLAGS[cpu], '-std=c11', '-Os', '-ffreestanding', f'-DKW_CPU_KIND={macro}', '-DKW_CFG_NUM_CORES=1',
            '-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP', *(f'-DKW_CFG_{n}=1' for n in ('FW', 'FS', 'MODULES', 'DRIVER_MODULES', 'SHELL')),
            '-include', 'kw/kw_config.h',
            *(f'-I{ROOT}/{d}' for d in ('include', 'arch/arm/include', 'lib/libc/include'))]


class Case(ToolTest):
    def kwmod(self, *args, status=0, text=''):
        r = self.run_tool('kwmod.py', *args)
        self.expect(r, status, text)
        if status:
            self.assertRegex(r.stderr, r'(?m)^kwmod: ')
        return r

    def read(self, name):
        with open(self.path(name), 'rb') as f:
            return f.read()

    def cc(self, *args, status=0, text='', compiler=CC):
        r = subprocess.run([compiler, *args], capture_output=True, text=True, errors='replace')
        self.assertEqual(r.returncode, status, r.stderr)
        self.assertIn(text, r.stderr)
        return r

    def exports(self, header, lines, *more, status=0, text='', cpu='cortex-m0', out='t', cflags=(), here=True, other=''):
        """Runs kwmod.py exports on h.h, m.c with `lines` in group kernel and other.c with `other` in group ipc, then
        kwmod.py table. -> {export: (key, tag)}; the output of the first stays in self.said"""
        self.write('h.h', header)
        flags = self.write('cflags.txt', '\n'.join([*FLAGS[cpu], *['-I' + self.dir.name] * here, f'-I{ROOT}/include', '-include',
                                                    'kw/kw_export.h', *cflags]) + '\n')
        sources = self.write('sources.txt', '\n'.join([self.write('m.c', lines_of(lines)),
                                                       self.write('other.c', lines_of(other, 'ipc'))]) + '\n')
        r = self.kwmod('exports', '--cpu', cpu, '--json', self.path(out + '.json'), '--keys', self.path(out + '.keys'),
                       '--abi-text', self.path(out + '.abi'), '--cc', CC, '--cflags-file', flags, *more, '--sources', sources,
                       status=status, text=text)
        self.said = r.stdout
        if status:
            self.assertFalse(os.path.exists(self.path(out + '.json')))              # so the next build runs it again
                # 다음 빌드에서 다시 실행되게 한다
            return {}
        self.table(out)
        return self.abi(out)

    def table(self, out='t', *more, groups='ALL', status=0, text=''):
        return self.kwmod('table', '--json', self.path(out + '.json'), '--groups', groups, *more, '-o', self.path(out + '.c'),
                          status=status, text=text)

    def abi(self, out='t'):
        lines = self.read(out + '.abi').decode().splitlines()
        return {name: (key, tag) for name, key, tag in (line.split(' ', 2) for line in lines)}


class Tables(ToolTest):
    def test_kinds_are_those_of_the_header_and_of_the_build(self):
        self.assertEqual({k: v[1] for k, v in NUMBERS.items()}, {k: v[0] for k, v in kwmod.KINDS.items()})
        self.assertEqual(set(FLAGS), {k for k, v in kwmod.KINDS.items() if v[1] == kwelf.EM_ARM})
        self.assertEqual(len(FLAGS), 8)

    def test_key_vectors(self):
        for name, tag, key in (('kw_tick_get', 'v=0;func;;', 0x584ae8f9),
                               ('kw_tick_get', 'v=0;func;func()uint64;KW_CFG_TICK_HZ=1000,', 0x53abfde9),
                               ('kw_tick_get', 'v=1;func;func()uint64;KW_CFG_TICK_HZ=1000,', 0xdc6eaa2d),
                               ('fw_var', 'v=0;data;var int32;', 0x37312ff3),
                               ('__aeabi_uldivmod', 'v=0;func;;', 0xcc3a1c07)):
            self.assertEqual(id_of(name, tag), key)

    def test_keys_without_a_compiler(self):
        """--no-digest: only name, kind and v= count; the file says so with tagalg=0."""
        source = self.write('m.c', '#include <kw/kw_export.h>\n' +
                            lines_of('# comment\ninclude h.h\nconst N\nf   # one\nv data\ng = h nodecl v=2\n'))
        r = self.run_tool('kwmod.py', 'exports', '--cpu', 'host', '--no-digest', '--json', self.path('t.json'), '--keys',
                          self.path('t.keys'), '--depfile', self.path('a b.d'), '--cc', 'cc', '--cflags-file',
                          self.write('flags', f'-I{ROOT}/include\n'), '--sources', self.write('list', source + '\n'))
        self.expect(r, 0, 'exports: 3 symbols in 1 groups')
        with open(self.path('t.keys')) as f:
            self.assertEqual(f.read(), f'kwkeys 1 cpu=host tagalg=0\n{id_of("f", "v=0;func;;"):08x} func f\n'
                             f'{id_of("g", "v=2;func;;"):08x} func g v=2\n{id_of("v", "v=0;data;;"):08x} data v\n')

    def test_command_line(self):
        out = ('--json', self.path('t.json'), '--keys', self.path('t.keys'), '--sources', 'x')
        cc = ('--cc', 'gcc', '--cflags-file', 'x')
        for args in ((), ('nothing',), ('exports', '--cpu', 'cortex-m9', *cc, *out), ('exports', '--cpu', 'host', *cc, *out),
                     ('exports', '--cpu', 'cortex-m0', '--cc', 'gcc', *out), ('exports', '--cpu', 'cortex-m0', *cc, *out[:4]),
                     ('exports', '--cpu', 'host', '--no-digest', '--sdk-include', 'x', *cc, *out),
                     ('table', '--json', 'x', '-o', 'y')):
            r = self.run_tool('kwmod.py', *args)
            self.expect(r, 2, 'usage: kwmod.py')


HEADER = '''
typedef struct node { struct node *next; } node_t;
struct big { int x[9]; };
struct ops { int (*rd)(void *p); void (*wr)(int v); };
typedef struct ops ops_t;
struct dev {
    node_t n;
    struct big *link;
    const struct ops *fops;
    const ops_t *t;
    int (*cb)(struct big *b, ...);
    const void *table;
    short a[2];
};
struct cls { int (*op)(void); };
int f(struct dev *d, unsigned char c);
int internal_f(struct dev *d, unsigned char c);
extern int v;
void g(void);
'''


@unittest.skipUnless(shutil.which(CC), f'needs {CC}')
class Exports(Case):
    def test_text_of_a_declaration(self):
        ops = 'ops{rd func(*byte)int32;wr func(int32);}#8'
        have = self.exports(HEADER, 'include h.h\nf\nv data\n')
        self.assertEqual(have['f'][1], 'v=0;func;func(*dev{n node{next *node;}#4;link *big;fops *' + ops + ';t *' + ops +
                         ';cb func(*big{x [9]int32;}#36,...)int32;table *byte;a [2]int16;}#28,uint8)int32;')
        self.assertEqual(have['v'][1], 'v=0;data;var int32;')
        self.assertEqual(have['v'][0], f'{id_of("v", "v=0;data;var int32;"):08x}')

    def test_names_of_structures(self):
        """One text from every version of GCC: the dump of GCC 10 has the members where later ones have the name."""
        header = '''
struct s { int a; };
struct twin { int a; };
typedef struct s s_t, *ps_t;
typedef const s_t s2_t;
typedef struct { int a; } bare_t;
typedef struct self self;
struct self { self *next; };
struct in { s2_t m; ps_t p; bare_t b; };
const struct twin *f(void);
s2_t *g(const struct in *i, const self *x);
'''
        have = self.exports(header, 'include h.h\nf\ng\n')
        self.assertEqual(have['f'][1], 'v=0;func;func()*twin{a int32;}#4;')
        self.assertEqual(have['g'][1], 'v=0;func;func(*in{m s{a int32;}#4;p *s;b bare_t{a int32;}#4;}#12,*self{next *self;}#4)*s{a int32;}#4;')

    def test_dump_that_ends_early(self):
        text = '*struct { a [3+1]int32; f *func(*byte, uint8) int32; n *_node; }'
        dump = kwmod.Dump('type _node struct { x int32; }\n')
        self.assertEqual(dump.parse(text)[0], 'ptr')
        for end in range(len(text)):
            with self.assertRaises(kwmod.Fail, msg=text[:end]):
                dump.parse(text[:end])

    def changed(self, manifest, old, new, header=HEADER):
        """Exports whose key differs after `old` was replaced by `new` in the header."""
        self.assertIn(old, header)
        a, b = self.exports(header, manifest), self.exports(header.replace(old, new), manifest)
        return sorted(n for n in a if a[n][0] != b[n][0])

    def test_changes_that_a_key_sees(self):
        manifest = 'include h.h\nf uses=cls\ng\nv data\n'
        for old, new, want in (
                ('int x[9]', 'int x[8]', ['f']),                                    # layout behind a callback
                    # 콜백이 가리키는 데이터 배치
                ('void (*wr)(int v)', 'int (*ex)(void); void (*wr)(int v)', ['f']),  # operation tables
                    # 연산 표
                ('int (*op)(void)', 'int (*op)(void), (*op2)(void)', ['f']),        # only through uses=
                    # uses=를 통해서만 참조한다
                ('short a[2]', 'short a[3]', ['f']), ('short a[2]', 'char a[4]', ['f']),
                ('node_t n;', 'node_t n, n2;', ['f']),                              # embedded structure
                    # 내부에 포함된 구조체
                ('unsigned char c)', 'unsigned short c)', ['f']), ('void g(void)', 'int g(void)', ['g']),
                ('void g(void)', 'void g(int a)', ['g']), ('extern int v', 'extern short v', ['v'])):
            self.assertEqual(self.changed(manifest, old, new), want, new)

    def test_changes_that_a_key_does_not_see(self):
        manifest = 'include h.h\nf\ng\nv data\n'
        for old, new in (('int f(struct dev *d, unsigned char c)', 'int f(const struct dev *dev, unsigned char xx)'),
                         ('int (*op)(void)', 'int (*op)(void), (*op2)(void)'), ('extern int v', 'extern signed v')):
            self.assertEqual(self.changed(manifest, old, new), [], new)
        self.assertEqual(self.changed('include h.h\nopaque dev\nf\n', 'short a[2]', 'short a[3]'), [])
        # An opaque type that a line names is covered there and nowhere else: by its tag or by its typedef name.
        # 한 줄에서 지정한 불투명 타입은 태그나 typedef 이름으로 그 줄에만 반영된다.
        opaque = 'struct obj { int n; };\ntypedef struct obj obj_t;\nint o_init(obj_t *o);\nint o_use(obj_t *o);\n'
        for name in ('obj', 'obj_t'):
            lines = f'include h.h\nopaque {name}\no_init uses={name}\no_use\n'
            self.assertEqual(self.changed(lines, 'int n', 'char n', opaque), ['o_init'], name)
        self.assertEqual(self.changed('include h.h\nopaque obj\no_init uses=obj_t\no_use\n', 'int n', 'char n', opaque), ['o_init'])
        # A structure that is only pointed to from inside a structure is a link.
        # 다른 구조체 안에서 포인터로만 가리키는 구조체는 연결 관계다.
        self.assertEqual(self.changed('include h.h\nf\n', 'int x[9]', 'int x[8]', HEADER.replace('struct big *b, ...', 'int b, ...')), [])

    def test_constants_versions_and_nodecl(self):
        have = self.exports('#define N 5\nenum { M = -2 };\nint f(void);\n', 'include h.h\nconst N M\nf v=3\ng nodecl\n')
        self.assertEqual((have['f'][1], have['g'][1]), ('v=3;func;func()int32;N=5,M=-2,', 'v=0;func;;N=5,M=-2,'))
        # The constants of a group enter only its own keys.
        # 그룹의 상수는 해당 그룹의 키에만 반영된다.
        other = 'include h.h\nconst N\nk\n'
        header = '#define N 5\nint f(void);\nint k(void);\n'
        a = self.exports(header, 'include h.h\nf\n', other=other)
        b = self.exports(header.replace('5', '6'), 'include h.h\nf\n', other=other)
        self.assertEqual((a['f'] == b['f'], a['k'] == b['k']), (True, False))

    def test_errors_name_file_and_line(self):
        header = 'int f(void);\nextern int v;\n#define TEXT "x"\n'
        for manifest, text in (
                ('include h.h\nf bogus\n', "m.c:2: unknown word 'bogus'"),
                ('include h.h\nf\nf\n', 'm.c:3: f is exported already'),
                ('include h.h\nnope\n', 'm.c:2: no included header declares nope'),
                ('include h.h\nf data\n', 'm.c:2: f is declared as a function'),
                ('include h.h\nv\n', 'm.c:2: v is declared as a variable'),
                ('include h.h\nf uses=nix\n', 'm.c:2: no included header defines the type nix'),
                ('include h.h\nf uses=,\n', "m.c:2: '' is not a C identifier"),
                ('include h.h\n9x\n', "m.c:2: '9x' is not a C identifier"),
                ('include h.h\nconst N+1\nf\n', r"m.c:2: 'N\+1' is not a C identifier"),
                ('include h.h\nconst TEXT\nf\n', r'm.c:2:\d+: error: .* is not an integer constant'),
                ('include none.h\nf\n', r'the probe does not compile: .*m.c:1:\d+: .*none\.h'),
                ('__aeabi_idiv nodecl\n', r'm.c:1: __aeabi_idiv is exported without __aeabi_idivmod \(same libgcc member '
                                          r'_divsi3.o\): export both or neither')):
            self.exports(header, manifest, status=1, text=text)
        self.exports(header, '__aeabi_idiv nodecl\n__aeabi_idivmod nodecl\n__aeabi_lmul nodecl\n')

    def test_declarations_that_gcc_leaves_out(self):
        header = 'struct s { int a; } __attribute__((aligned(32)));\nint f(struct s *s);\ntypedef int fn_t(int);\nint g(fn_t *x);\n'
        for name in 'fg':
            self.exports(header, f'include h.h\n{name}\n', status=1,
                         text=f'm.c:2: GCC cannot describe a type in the declaration of {name} ')

    def test_unions_and_bit_fields_are_reported(self):
        self.exports('union u { int a; char b[4]; };\ntypedef struct { unsigned x:3, y:5; } bf_t;\n'
                     'struct s { int q; union { int a; float b; } z; };\nstruct ok { int a[(1 ? 2 : 3)]; };\n'
                     'typedef struct __attribute__((packed)) pk { char c; union u v; } pk_t;\nstruct unused { int a:1; };\n'
                     'int f(union u *p, bf_t *b, struct s *s, struct ok *o, pk_t *k);\n', 'include h.h\nf\n')
        self.assertEqual([x for x in self.said.splitlines() if x.startswith('abi-blind')],
                         [f'abi-blind: {name}' for name in ('bf_t', 'pk', 's', 'u')])

    def test_structures_behind_a_pointer_member_are_reported(self):
        header = 'struct msg { int len; };\nstruct xfer { struct msg *msgs; int n; };\nint k(struct xfer *x);\nint k2(struct xfer *x);\n'
        plain = self.exports(header, 'include h.h\nk\n')
        self.assertIn('abi-link: msg (a pointer member leads to it; first in the declaration of k)', self.said)
        self.assertEqual(self.changed('include h.h\nk\n', 'int len', 'char len', header), [])
        answered = self.exports(header, 'include h.h\nnofollow msg\nk\n')
        self.assertNotIn('abi-link', self.said)
        self.assertEqual(answered, plain)                   # nofollow changes no key
                                                            # nofollow는 어떤 키도 바꾸지 않는다
        self.assertEqual(self.changed('include h.h\nk uses=msg\n', 'int len', 'char len', header), ['k'])
        self.assertNotIn('abi-link', self.said)
        self.exports(header, 'include h.h\nk2 uses=msg\nk\n')
        self.assertIn('first in the declaration of k)', self.said)      # uses= answers for its own export only
            # uses=는 해당 내보내기에만 영향을 준다
        # the same structure is a parameter, or one of an operation, elsewhere in the declaration: the key covers it
        # 선언의 다른 곳에서 같은 구조체가 함수나 연산의 매개변수로 쓰이면 키에 포함한다
        self.exports('struct msg { int len; };\nstruct xfer { struct msg *msgs; };\nstruct ops { int (*set)(struct msg *m); };\n'
                     'int k(struct xfer *x, struct ops *o);\nint k2(struct xfer *x, struct msg *m);\n', 'include h.h\nk\nk2\n')
        self.assertNotIn('abi-link', self.said)

    def test_table(self):
        flags = [*WARNINGS, '-std=c11', '-I' + self.dir.name, f'-I{ROOT}/include', '-c', self.path('t.c'), '-o', self.path('t.o')]
        manifest = 'include h.h\nf = internal_f\ng\n'
        self.exports(HEADER, manifest)
        source = self.read('t.c').decode()
        keys = [int(k, 16) for k in re.findall(r'\{ 0x(\w{8})u, kw_exp_\d+ \}', source)]
        self.assertEqual((len(keys), keys), (2, sorted(keys)))
        self.cc(*FLAGS['cortex-m0'], *flags)
        undefined = {y.name for y in kwelf.Elf(self.path('t.o')).symbols if y.name and y.shndx == kwelf.SHN_UNDEF}
        self.assertEqual(undefined, {'internal_f', 'g'})
        self.cc(*flags, compiler='cc')                      # the host compiler, too
                                                            # 호스트 컴파일러도 포함한다
        # An alias must have the prototype of its target.
        # 별칭의 함수 원형은 원본과 같아야 한다.
        self.exports(HEADER.replace('int internal_f(struct dev *d, unsigned char c)',
                                    'int internal_f(struct dev *d, unsigned short c)'), manifest)
        self.cc(*FLAGS['cortex-m0'], *flags, status=1, text='export f: prototype differs from internal_f')
        self.exports('', '# nothing\n')
        self.assertIn('kw_export_count = 0u', self.read('t.c').decode())
        self.cc(*FLAGS['cortex-m0'], *flags)

    def test_two_exports_with_one_key(self):
        source = self.write('m.c', lines_of('a nodecl\nb nodecl v=1\n'))
        args = ('exports', '--cpu', 'host', '--no-digest', '--json', self.path('t.json'), '--keys', self.path('t.keys'), '--cc', CC,
                '--cflags-file', self.write('flags', f'-I{ROOT}/include\n-include\nkw/kw_export.h\n'),
                '--sources', self.write('list', source + '\n'))
        for value, text in ((0x1234, 'm.c:2: b has the key of a: add v=2 to one of them'),
                            (0, 'm.c:1: a has the key of no symbol: add v=1')):
            with mock.patch.object(kwmod, 'id32', lambda _, value=value: value), \
                    mock.patch('builtins.print') as said:
                self.assertEqual(self.run_in_process(kwmod, *args), 1)
            self.assertIn(text, str(said.call_args))

    def test_baseline(self):
        header, manifest = 'struct s { int a; };\nint f(struct s *p);\nint g(void);\nint h(void);\n', 'include h.h\nf\ng\nh\n'
        grown = header.replace('int a;', 'int a, b;')
        self.exports(header, manifest, out='old')
        gate = ('--baseline', self.path('old.keys'))
        self.exports(header, manifest, *gate, '--strict')
        self.exports(header + 'int i(void);\n', manifest + 'i\n', *gate, '--strict')
        self.exports(grown, manifest, *gate)                                                # only told
            # 알리기만 한다
        self.exports(grown, manifest, *gate, '--strict', status=1, text='changed: f .*1 exports break modules')
        self.exports(header, 'include h.h\nf\nh\n', *gate, '--strict', status=1, text='removed: g')
        self.exports(grown, manifest.replace('f\n', 'f v=1\n'), *gate, '--strict')
        self.assertIn(b' func f v=1\n', self.read('t.keys'))
        self.exports(grown, manifest, out='new')
        self.kwmod('abidiff', self.path('old.keys'), self.path('old.keys'))
        self.kwmod('abidiff', self.path('old.keys'), self.path('new.keys'), status=1, text='changed: f')
        self.exports(header, manifest, cpu='cortex-m3', out='m3')
        self.kwmod('abidiff', self.path('old.keys'), self.path('m3.keys'), status=1, text='not comparable')

    def test_headers_of_the_sdk(self):
        """What the headers of the export lines include goes into the SDK, except below --sdk-skip."""
        top = self.path('a tree')                                       # a blank, as a build directory may have
            # 빌드 디렉터리에 있을 수 있는 공백
        for name, text in (('inc/pub.h', '#include "deep/more.h"\n#include "chip.h"\nstruct s { more_t m; };\nint f(struct s *p);\n'),
                           ('inc/deep/more.h', '#include <stdint.h>\ntypedef int32_t more_t;\n'), ('chip/chip.h', '#define CHIP 1\n')):
            self.write(f'a tree/{name}', text)
        dep = self.path('a tree/out/t.d')
        self.write('a tree/out/x', '')
        args = ('--depfile', dep, '--sdk-include', f'{top}/sdk', '--sdk-skip', f'{top}/chip', '--sdk-skip', f'{ROOT}/include')
        flags = [f'-I{top}/inc', '-I', f'{top}/chip', f'-I{top}/out']
        self.exports('', 'include pub.h\nf\n', *args, out='a tree/out/t', cflags=flags, here=False)
        have = sorted(os.path.relpath(os.path.join(d, n), f'{top}/sdk') for d, _, names in os.walk(f'{top}/sdk') for n in names)
        self.assertEqual(have, ['deep/more.h', 'pub.h'])
        self.assertTrue(self.read('a tree/out/t.d').decode().startswith(f'{top}/out/t.json:'.replace(' ', '\\ ')))
        os.utime(f'{top}/sdk/pub.h', (1, 1))
        os.utime(f'{top}/sdk/deep/more.h', (1, 1))
        self.write('a tree/inc/deep/more.h', 'typedef int more_t;\n')
        self.exports('', 'include pub.h\nf\n', *args, out='a tree/out/t', cflags=flags, here=False)
        self.assertEqual(os.stat(f'{top}/sdk/pub.h').st_mtime, 1)       # the same contents are not written again
            # 내용이 같으면 다시 쓰지 않는다
        self.assertEqual(self.read('a tree/sdk/deep/more.h'), b'typedef int more_t;\n')


# Declarations of an invented firmware. The macros without a definition in kw/kw_module.h of the tree come with its
# loader for format 2; the text is that of the format's header.
# 가상의 펌웨어 선언이다. 이 트리의 kw/kw_module.h에 정의가 없는 매크로는 형식 2용 로더에서 제공한다. 텍스트는 해당 형식의
# 헤더에서 가져왔다.
API = '''#include <kw/kw_module.h>
#ifndef KW_IMPORTED
#define KW_IMPORTED(fn) (__extension__({ extern void *const __kwi_##fn __attribute__((weak)); __kwi_##fn != (void *)0; }))
#endif
#ifndef KW_IMPORT_DATA
#define KW_IMPORT_DATA(type, sym) extern type *const __kwi_##sym
#define KW_DATA(sym) (*__kwi_##sym)
#endif
int fw_f(int x);
extern int fw_v, fw_a[4];
int fw_w(void) __attribute__((weak));
int fw_n(void) __attribute__((weak));
'''
KEYS = {'fw_f': 'func', 'fw_v': 'data', 'fw_a': 'data', 'fw_w': 'func', '__aeabi_uidiv': 'func',
        '__aeabi_uidivmod': 'func', '__aeabi_lmul': 'func'}
DRIVER = 'static int in(void) { return fw_f(1); }\nKW_MODULE("m", 1, in, 0);\n'


class ModuleCase(Case):
    def keys(self, cpu, names=KEYS, name='k.keys'):
        return self.write(name, f'kwkeys 1 cpu={cpu} tagalg=1\n' +
                          ''.join(f'{id_of(n):08x} {kind} {n}\n' for n, kind in sorted(names.items())))

    def compile(self, cpu, source, name='m', extra=()):
        o = self.path(name + '.o')
        self.cc(*image_cflags(cpu), *WARNINGS, *MODULE_CFLAGS, *extra, '-c', self.write(name + '.c', source), '-o', o)
        return o

    def link(self, cpu, *objects, keys=None, kind=None, status=0, text=''):
        """Stubs and link; self.stubs is what the tool said. kind: --cpu if it is not the name of the flags."""
        libgcc = self.cc(*FLAGS[cpu], '-print-libgcc-file-name').stdout.strip()
        self.stubs = self.kwmod('stubs', '--cpu', kind or cpu, '--keys', keys or self.keys(kind or cpu), '--libgcc', libgcc,
                                '-o', self.path('s.S'), *objects)
        self.cc(*FLAGS[cpu], '-nostdlib', '-nostartfiles', '-Wl,-q', '-Wl,-e,0', f'-Wl,-T{ROOT}/scripts/kwmod.ld',
                '-Wl,--fatal-warnings', *objects, self.path('s.S'), '-lgcc', '-o', self.path('m.elf'),
                status=status, text=text)

    def pack(self, cpu, *args, status=0, text=''):
        self.kwmod('pack', '--cpu', cpu, '-o', self.path('m.kwm'), *args, self.path('m.elf'), status=status, text=text)
        return None if status else kwmod.Kwm(self.path('m.kwm'))

    def module(self, cpu, source, *args, status=0, text='', extra=(), keys=None):
        """Compiles, links and packs API + source."""
        self.link(cpu, self.compile(cpu, API + source, extra=extra), keys=keys)
        return self.pack(cpu, *args, status=status, text=text)


@unittest.skipUnless(shutil.which(CC), f'needs {CC}')
class Modules(ModuleCase):
    def test_every_kind(self):
        source = '''
static const float tab[] = { 1.5f, 2.5f };
static double acc;
static int in(void)
{
    acc += tab[fw_v & 1] * 3.5;
    fw_f((int)(acc * 1e3));
    if (fw_w)
        fw_w();
    return fw_a[2] + (int)((unsigned)fw_v / 7u);
}
static void ex(void) { }
KW_MODULE("m", 3, in, ex);
'''
        for cpu in FLAGS:
            m = self.module(cpu, source)
            self.assertEqual((m.abi, m.cpu, m.fault, m.type, m.version, m.name, m.flags),
                             (2, NUMBERS[cpu][1], None, 1, 3, 'm', 0))
            self.assertEqual((m.stack, m.prio, m.exit is None), (0, 0, False))
            self.assertIn(m.bss, (8, 12))                           # acc, and the gap before it
                # acc와 그 앞의 빈 공간
            self.assertLessEqual({id_of(n) for n in ('fw_f', 'fw_v', 'fw_a', 'fw_w')}, {key | 1 for _, key, _ in m.imports})
            self.kwmod('check', '--keys', self.path('k.keys'), self.path('m.kwm'))
            for other in FLAGS:
                if other != cpu and {cpu, other} not in ALIKE:
                    self.pack(other, status=1, text='float ABI|compiled for another CPU than ' + other)

    def test_softfp_is_refused(self):
        with mock.patch.dict(FLAGS, {'softfp': ['-mcpu=cortex-m4', '-mthumb', '-mfloat-abi=softfp', '-mfpu=fpv4-sp-d16']}):
            self.link('softfp', self.compile('softfp', API + DRIVER), kind='cortex-m4')
        self.pack('cortex-m4', status=1, text='build attribute 10 = 6')
        self.pack('cortex-m4f', status=1, text='float ABI')

    def test_bytes_of_the_file(self):
        """Every field of a small driver, against the format and not against the tool's own reader."""
        self.module('cortex-m3', DRIVER, extra=VENEERS)
        d = self.read('m.kwm')
        magic, abi, cpu, image, text, bss, units, entry, exit_, stack, kind, prio, version, align, flags = \
            struct.unpack_from('<2sBBHHHHHHHBBHBB', d)
        self.assertEqual((magic, abi, cpu, bss, units, exit_, stack, kind, prio, version, align, flags),
                         (b'KW', 2, 3, 0, 1, 0xFFFF, 0, 1, 0, 1, 3, 0))
        self.assertEqual((image, d[24:40], len(d)), (text, b'm'.ljust(16, b'\0'), 44 + 4 * image + 2))
        self.assertLess(entry, 2 * text)
        self.assertEqual(struct.unpack('<I', d[-4:])[0], zlib.crc32(d[:-4]))
        self.assertEqual(zlib.crc32(d), 0x2144DF1C)
        unit, = struct.unpack_from('<H', d, 40 + 4 * image)
        self.assertTrue(unit & 0x8000)
        slot = 40 + 4 * (unit & 0x7FFF)
        self.assertEqual(d[slot - 4:slot + 4], bytes.fromhex('dff800f0') + struct.pack('<I', id_of('fw_f')))    # ldr.w pc, [pc]
            # ldr.w pc, [pc] 명령

    def test_veneer_of_armv6m(self):
        m = self.module('cortex-m0', DRIVER, extra=VENEERS)
        (slot, key, sites), = m.imports
        self.assertEqual((key, sites), (id_of('fw_f'), []))
        at = 40 + slot
        self.assertEqual(m.data[at - 4:at - 2], bytes.fromhex('fc46'))              # mov ip, pc
            # mov ip, pc 명령
        branch, = struct.unpack_from('<H', m.data, at - 2)
        self.assertEqual(branch >> 11, 0x1C)                                        # b tail
            # b tail 명령
        tail = at + 2 + 2 * ((branch & 0x7FF) - (0x800 if branch & 0x400 else 0))
        self.assertEqual(m.data[tail:tail + 10], bytes.fromhex('03b46046006801 9001bd'))

    def test_imports_of_three_tails(self):
        names = {f'fn{i:03}': 'func' for i in range(520)}
        source = ''.join(f'int {n}(void);\n' for n in names) + 'static int in(void) { return ' + ' + '.join(f'{n}()' for n in names) + \
            '; }\nKW_MODULE("m", 1, in, 0);\n'
        m = self.module('cortex-m0', source, keys=self.keys('cortex-m0', names), extra=VENEERS)
        self.assertEqual((len(m.imports), self.stubs.stdout.strip()), (520, 'stubs: 520 veneers, 0 slots, 0 literals'))
        self.assertEqual(self.read('s.S').count(b'__kwm_tail2:'), 1)
        self.assertEqual({key for _, key, _ in m.imports}, {id_of(n) for n in names})
        old = m.image
        m = self.module('cortex-m0', source, keys=self.keys('cortex-m0', names))
        self.assertEqual((len(m.imports), self.stubs.stdout.strip()), (520, 'stubs: 0 veneers, 0 slots, 520 literals'))
        self.assertEqual({key for _, key, _ in m.imports}, {id_of(n) for n in names})
        self.assertLess(m.image, old)

    def test_libgcc_member_that_uses_an_export(self):
        """_divdf3.o of ARMv6-M calls __aeabi_uidivmod, while the module itself calls only __aeabi_uidiv."""
        for cpu in ('cortex-m0', 'cortex-m3'):
            self.module(cpu, 'double x = 3, y = 7;\nunsigned a = 5, b = 2;\n'
                             'static int in(void) { x = x / y; return (int)(a / b); }\nKW_MODULE("m", 1, in, 0);\n')

    def test_one_of_the_64_bit_divisions_exported(self):
        source = '''static volatile long long a = -1000;
static volatile unsigned long long b = 77;
static int in(void) { return (int)(a / (long long)b) + (int)(b / 7u) + (int)(a % 5); }
KW_MODULE("m", 1, in, 0);
'''
        both = {'__aeabi_uldivmod', '__aeabi_ldivmod'}
        for cpu, names in itertools.product(('cortex-m0', 'cortex-m3'), ({'__aeabi_uldivmod'}, {'__aeabi_ldivmod'}, both, set())):
            m = self.module(cpu, source, keys=self.keys(cpu, {n: 'func' for n in names}))
            self.assertEqual({key for _, key, _ in m.imports}, {id_of(n) for n in names})

    def test_weak_imports(self):
        m = self.module('cortex-m3', 'static int in(void) { return (fw_w ? fw_w() : 0) + (fw_n ? fw_n() : 5) + KW_IMPORTED(fw_n); }\n'
                                     'KW_MODULE("m", 1, in, 0);\n')
        self.assertEqual(sorted(key for _, key, _ in m.imports), [0, id_of('fw_w') & ~1])
        self.assertIn("weak reference to 'fw_n'", self.stubs.stderr)
        self.expect(self.run_tool('kwmod.py', 'info', '--keys', self.path('k.keys'), self.path('m.kwm')), 0,
                    r'fw_w \(weak\): slot .*in no key file \(weak\)|in no key file \(weak\): slot .*fw_w \(weak\)')
        # The firmware may lack a weak import, but not a strong one.
        # 펌웨어에 약한 임포트는 없어도 되지만 강한 임포트는 반드시 있어야 한다.
        self.kwmod('check', '--keys', self.keys('cortex-m3', {}), self.path('m.kwm'))

    def test_addresses_of_imports_carry_their_addend(self):
        m = self.module('cortex-m0', '''static int d = 4;
int *volatile p[] = { &fw_a[3], &fw_v, &d };
int (*volatile q)(int) = fw_f;
static int in(void) { return *p[0] + q(1) + fw_f(2); }
KW_MODULE("m", 1, in, 0);
''')
        addends = {key: [word for _, word in sites] for _, key, sites in m.imports}
        # One word of fw_v and one of fw_f holds the key; no word of fw_a can, because each one has an addend.
        # fw_v와 fw_f의 워드 하나씩이 키를 담는다. fw_a의 워드는 모두 가산값이 있어 키를 담을 수 없다.
        self.assertEqual(addends, {id_of('fw_a'): [12], id_of('fw_v'): [], id_of('fw_f'): [0]})
        self.assertIn(kwelf.Elf(self.path('m.elf')).symbol('d'), [word for _, word in m.base])

    def test_order_of_the_fix_ups(self):
        """First the internal address words, then each import with its words: ascending, whatever order the records have."""
        count = 40
        m = self.module('cortex-m0', f'static int d[{count}] = {{ 1 }};\n'
                        'int *volatile own[] = { ' + ', '.join(f'&d[{i}]' for i in reversed(range(count))) + ' };\n'
                        'int *volatile imported[] = { &fw_a[1], &fw_v, &fw_a[2], &fw_a[0], &fw_v };\n' + DRIVER)
        offsets, slots = [off for off, _ in m.base], [slot for slot, _, _ in m.imports]
        self.assertGreaterEqual(len(offsets), count)
        self.assertEqual((offsets, slots), (sorted(offsets), sorted(slots)))
        sites = {key: words for _, key, words in m.imports}
        self.assertEqual([word for _, word in sites[id_of('fw_a')]], [4, 8])        # the word of &fw_a[0] is the slot
            # &fw_a[0]의 워드가 slot이다
        self.assertEqual([word for _, word in sites[id_of('fw_v')]], [0])

    def test_address_of_an_import_relative_to_the_code(self):
        """The distance to an import is unknown until the module is loaded."""
        self.module('cortex-m3', DRIVER + '__asm__(".data\\n.balign 4\\n.word fw_v - .\\n.text");\n'
                                          'int *volatile p = &fw_v;\n', status=1,
                    text='address of an import formed by code at .data')

    def test_driver_of_a_class(self):
        """The registration function of a class covers the driver object, the table and the class part of the data: a change
        refuses the driver modules of the class. A program that uses the class compiles no table and still loads."""
        header = '''#include <stdint.h>
struct dev;
struct drv { int (*probe)(const struct dev *d); const void *api; };
struct wdt_ops { int (*start)(const struct dev *d); int (*feed)(const struct dev *d); };
struct wdt_part { int lock; };
struct dev { const void *api; void *data; };
int wdt_register(const struct drv *d, uint32_t compat);
int wdt_feed(const struct dev *d);
'''
        lines = 'include h.h\nwdt_register uses=drv,wdt_ops,wdt_part\nwdt_feed\n'
        self.exports(header, lines)
        for name, code in (('driver', '''static int go(const struct dev *d) { (void)d; return 0; }
static const struct wdt_ops api = { go, go };
static const struct drv x = { go, &api };
static int in(void) { return wdt_register(&x, 7u); }
'''), ('user', 'static int in(void) { return wdt_feed(0); }\n')):
            source = API + '#include "h.h"\n' + code + f'KW_MODULE("{name}", 1, in, 0);\n'
            self.link('cortex-m0', self.compile('cortex-m0', source, extra=['-I' + self.dir.name]), keys=self.path('t.keys'))
            self.pack('cortex-m0')
            os.rename(self.path('m.kwm'), self.path(name + '.kwm'))
        for old, new, user in (('int (*feed)', 'int (*stop)(void); int (*feed)', 0), ('{ int lock; }', '{ int lock, ring; }', 0),
                               ('api; };\nstruct wdt_ops', 'api; int flags; };\nstruct wdt_ops', 0),
                               ('struct dev { const', 'struct dev { int state; const', 1)):         # a parameter of both functions
                                   # 두 함수 모두의 매개변수
            self.assertEqual(header.count(old), 1)
            self.exports(header.replace(old, new), lines, out='new')
            for name, status in (('driver', 1), ('user', user)):
                self.kwmod('check', '--keys', self.path('new.keys'), self.path(name + '.kwm'), status=status,
                           text='is not exported' if status else '')

    def test_a_module_names_itself(self):
        """kw_dev_get() and kw_dev_put() of a module pass the start of its image. They may end a function: nobody looks at the
        return address, which is that of the caller then."""
        source = '''#include <kw/device.h>
int f(const struct kw_device *dev);
int f(const struct kw_device *dev) { return kw_dev_get(dev); }
void g(const struct kw_device *dev);
void g(const struct kw_device *dev) { kw_dev_put(dev); }
int h(const struct kw_device *dev);
int h(const struct kw_device *dev) { return kw_dev_is_ready(dev) + kw_dev_error(dev) + (int)kw_dev_state(dev); }
''' + DRIVER
        names = {'kw_dev_get_from', 'kw_dev_put_from', 'kw_dev_is_ready', 'kw_dev_error', 'kw_dev_state'}
        for cpu in ('cortex-m0', 'cortex-m3', 'cortex-m7'):
            with self.subTest(cpu=cpu):
                m = self.module(cpu, source, keys=self.keys(cpu, {**KEYS, **dict.fromkeys(names, 'func')}))
                self.assertEqual({key for _, key, _ in m.imports}, {id_of(n) for n in (*names, 'fw_f')})
                self.assertEqual(kwelf.Elf(self.path('m.elf')).symbol('__kwm_self'), 0)             # image word 0
                    # 이미지 워드 0
                self.assertTrue(m.base)                         # words to which the loader adds the load address, and nothing more
                                                                # 로더가 적재 주소만 더하는 워드들
                self.assertEqual({word for _, word in m.base}, {0})
                code = subprocess.run(['arm-none-eabi-objdump', '-d', '--no-show-raw-insn', self.path('m.o')], capture_output=True, text=True, check=True).stdout
                f = re.search(r'<f>:\n(.*?)\n\n', code, re.S)[1]
                self.assertRegex(f, r'\bblx\s+r\d' if cpu == 'cortex-m0' else r'\bbx\s+r\d')         # ARMv7-M: a tail call
                    # ARMv7-M의 꼬리 호출

    def test_plain_main(self):
        source = 'int main(int argc, char **argv) { return argc + argv[0][0]; }\n'
        given = ('--type', 'app', '--name', 'prog', '--stack')
        m = self.module('cortex-m0', source, *given, '1024', '--prio', '5', '--version', '9')
        self.assertEqual((m.type, m.name, m.stack, m.prio, m.version, m.exit), (2, 'prog', 1024, 5, 9, None))
        self.assertEqual(self.pack('cortex-m0', *given, '1024').prio, 0xFF)
        for args, text in (((*given, '250'), 'stack size 250'), ((*given, '262144'), 'stack size 262144'),
                           (('--type', 'app', '--name', 'a' * 16, '--stack', '512'), '1 to 15 printable'),
                           ((), r'a plain main\(\) needs --type app'), ((*given, '512', '--prio', '300'), 'priority above 255'),
                           ((*given, '512', '--version', '65536'), 'version above 65535')):
            self.pack('cortex-m0', *args, status=1, text=text)
        self.module('cortex-m0', DRIVER, '--type', 'app', status=1, text='--type: the module describes itself')
        self.module('cortex-m0', 'int other(void);\nint other(void) { return 1; }\n', *given, '512', status=1, text=r'no main\(\)')

    def test_pointers_outside_their_object(self):
        """Legal C: one past the last constant is the first data address, and a loop may start before its array."""
        m = self.module('cortex-m3', DRIVER + '''__attribute__((section(".rodata.zz"))) const int last[1] = { 7 };
const int *volatile past = &last[1];
''')
        self.assertIn(m.text, [word for _, word in m.base])
        loops = '''
struct regval { unsigned reg, val; };
static const struct regval tab[16] = { { 0, 1 }, { 4, 2 }, { 8, 3 }, { 12, 4 } };
static int first[4] = { 1, 2, 3, 4 };
static int in(void)
{
    const struct regval *p;
    int *q, sum = 0;

    for (p = tab; p < tab + 16; p++) {
        *(volatile unsigned *)(0x40001000u + p->reg) = p->val;
        fw_f(1);
    }
    for (q = first + 3; q >= first; q--)
        sum += fw_f(*q);
    return sum;
}
KW_MODULE("tab", 1, in, 0);
'''
        for cpu in ('cortex-m0', 'cortex-m3'):
            self.module(cpu, loops)

    def test_refused_modules(self):
        functions = r'must be functions of the module'
        for source, text, extra in (
                (DRIVER + 'struct __attribute__((packed)) { char c; int *p; } pk = { 1, &fw_v };\n', 'not aligned', ()),
                (DRIVER + 'int big[4] __attribute__((aligned(64)));\n', 'alignment 64', ()),
                (DRIVER + 'int huge[0x10001];\n', 'bss 262148 bytes', ()),
                (DRIVER + 'int huge[0x8000] = { 1 };\n', 'image 1310', ()),
                ('int code(void);\nint code(void) { return 0; }\nKW_MODULE("m", 1, fw_n, 0);\n', functions, ()),
                (DRIVER.replace(', 0)', ', (void (*)(void))0x2001)'), functions, ()),
                ('static void ex(void) { }\nKW_MODULE("m", 1, 0, ex);\n', r'no init\(\)', ()),
                ('static int in(void) { return 0; }\nKW_MODULE("a b", 1, in, 0);\n', '1 to 15 printable', ()),
                ('static int in(void) { return 0; }\nKW_MODULE("", 1, in, 0);\n', '1 to 15 printable', ()),
                ('static int in(void) { return 0; }\nKW_MODULE("m", 70000, in, 0);\n', 'version above', ()),
                ('static int in(void) { return 0; }\nKW_APP("m", 1, (void *)in, 100, 5);\n', 'stack size 100', ())):
            self.module('cortex-m3', source, status=1, text=text, extra=extra)

    def test_addresses_formed_by_movw(self):
        flags = [*(x for x in image_cflags('cortex-m3') if x != '-Os'), '-O2', '-mslow-flash-data', '-DKW_MODULE_BUILD=1']
        o = self.path('m.o')
        self.cc(*flags, '-c', self.write('m.c', API + DRIVER + 'int f2(void);\nint f2(void) { return fw_v; }\n'), '-o', o)
        self.link('cortex-m3', o)
        self.pack('cortex-m3', status=1, text='unsupported relocation type 47 .*-mword-relocations')

    def test_errors_of_the_link(self):
        o = self.compile('cortex-m0', API + 'int fw_mispelt(void);\nstatic int in(void) { return fw_mispelt(); }\n'
                                            'KW_MODULE("m", 1, in, 0);\n')
        self.link('cortex-m0', o, status=1, text="undefined reference to `fw_mispelt'")
        o = self.compile('cortex-m0', API + DRIVER + 'static int z;\n__attribute__((constructor)) static void c(void) { z = 1; }\n'
                                                     'int gz(void);\nint gz(void) { return z; }\n')
        self.link('cortex-m0', o, status=1, text='cannot have constructors')
        a, b = (self.compile('cortex-m0', API + DRIVER.replace('KW_MODULE', '#define kwm_info i' + x + '\nKW_MODULE'), x) for x in 'ab')
        self.link('cortex-m0', a, b, status=1, text='at most one KW_MODULE() or KW_APP()')

    def test_errors_of_the_stubs(self):
        o = self.compile('cortex-m0', API + 'extern void fw_v2(void);\nKW_IMPORT_DATA(int, fw_x);\n'
                                            'static int in(void) { fw_v2(); return KW_DATA(fw_x); }\nKW_MODULE("m", 1, in, 0);\n',
                         extra=VENEERS)                             # only a branch shows that data is called
                             # 분기만 보고 데이터를 호출한다는 사실을 알 수 있다
        head, line = 'kwkeys 1 cpu=cortex-m0 tagalg=1\n', '00000003 data fw_v2\n'
        out = ('-o', self.path('s.S'), o)
        for cpu, keys, text in (
                ('cortex-m0', head + line + '00000005 data fw_x\n', 'fw_v2 is exported as data but called as a function'),
                ('cortex-m0', head, 'fw_x is not exported by this firmware'),
                ('cortex-m3', head, 'made for CPU kind cortex-m0, not cortex-m3'),
                ('host', 'kwkeys 1 cpu=host tagalg=0\n', 'cannot be built for host'), ('cortex-m0', 'junk\n', 'not a key file'),
                ('cortex-m0', head + '3 data fw_v2\n', 'k:2: malformed line'), ('cortex-m0', b'\xff\xfe', 'not a text file')):
            self.kwmod('stubs', '--cpu', cpu, '--keys', self.write('k', keys), *out, status=1, text=text)
        self.link('cortex-m0', self.compile('cortex-m0', API + DRIVER))
        for path, text in ((self.path('m.elf'), 'not an object for cortex-m0'), (self.path('m.c'), 'not an ELF file'),
                           (self.path('none.o'), 'none.o')):
            self.kwmod('stubs', '--cpu', 'cortex-m0', '--keys', self.keys('cortex-m0'), '-o', self.path('s.S'), path, status=1, text=text)

    def test_check(self):
        self.module('cortex-m0', DRIVER)
        kwm, keys = self.path('m.kwm'), self.keys('cortex-m0')
        self.expect(self.kwmod('info', '--keys', keys, kwm), 0, 'm: driver, version 1, abi 2, cpu 0x01 .cortex-m0.*CRC and length ok.*fw_f')
        self.kwmod('check', '--keys', keys, kwm, text='m.kwm: ok')
        self.kwmod('check', '--keys', self.keys('cortex-m0', {'fw_v': 'data'}), kwm, status=1, text='is not exported')
        self.kwmod('check', '--keys', self.keys('cortex-m3'), kwm, status=1, text='the firmware has abi 2, cpu cortex-m3')
        good, keys = self.read('m.kwm'), self.keys('cortex-m0')
        damaged = bytearray(good)
        damaged[50] ^= 1
        self.kwmod('check', '--keys', keys, self.write('m.kwm', bytes(damaged)), status=1, text='damaged: wrong CRC')
        self.kwmod('check', '--keys', keys, self.write('m.kwm', good[:-2]), status=1, text='damaged: .* bytes instead of')
        self.write('m.kwm', good)
        self.why_not()
        self.priorities(good)
        # Files with a correct CRC that the loader refuses all the same.
        # CRC가 맞아도 로더가 거부하는 파일들.
        for at, value, text in ((3, b'\x02', 'the firmware has abi 2'), (23, b'\1', 'flags 1'), (6, b'\xff\xff', 'size of the image'),
                                (12, b'\xff\xff', 'entry point'), (14, b'\xfe\xff', r'exit\(\) outside'), (18, b'\3', 'type 3'),
                                (18, b'\2', 'stack size 0'), (22, b'\6', 'alignment code 6'), (24, b'\0', 'module name'),
                                (39, b'x', 'module name'), (len(good) - 6, b'\xff\x7f', 'fix-up outside the image')):
            body = bytearray(good[:-4])
            body[at:at + len(value)] = value
            self.write('m.kwm', bytes(body) + struct.pack('<I', zlib.crc32(body)))
            self.kwmod('check', '--keys', keys, kwm, status=1, text=text)

    def priorities(self, driver):
        """A program whose priority the firmware does not have; a key file of an older tool does not say how many it has."""
        few = self.write('few.keys', 'kwkeys 1 cpu=cortex-m0 tagalg=1 prios=8\n' + f"{id_of('fw_f'):08x} func fw_f\n")
        for prio, status in ((7, 0), (8, 1), (200, 1), (255, 0)):
            body = bytearray(driver[:-4])
            body[14:20] = struct.pack('<HHBB', 0xFFFF, 128, 2, prio)            # no exit(), 512 bytes of stack, a program
                # exit()가 없고 스택이 512바이트인 프로그램
            path = self.write('p.kwm', bytes(body) + struct.pack('<I', zlib.crc32(body)))
            self.kwmod('check', '--keys', few, path, status=status, text=f'priority {prio}: the firmware has 0 to 7' if status else 'ok')
            self.kwmod('check', '--keys', self.path('sdk/exports.keys'), path)

    def why_not(self):
        """With the keys that the module was built with the tool names what is missing, and what is declared in another way."""
        key, m = f"{id_of('fw_f'):08x}", self.path('m.kwm')
        built = self.keys('cortex-m0', name='sdk/exports.keys')
        self.write('sdk/exports.abi', f"fw_f {key} v=0;func;{'x' * 90}(int32)int32;\n")
        less = self.keys('cortex-m0', {'fw_v': 'data'}, 'less/exports.keys')
        other = self.write('other/exports.keys', 'kwkeys 1 cpu=cortex-m0 tagalg=1\n00000001 func fw_f\n')
        for keys, sdk, text in (
                (less, built, f'import 0x{key} fw_f: this firmware does not export it'),
                (less, less, rf'import 0x{key} is not exported, and it is not in \S*less/exports\.keys'),
                (other, built, rf'import 0x{key} fw_f: declared in another way here \(0x00000001\) kwmod:')):
            self.kwmod('check', '--keys', keys, '--built', sdk, m, status=1, text=text)
        self.write('other/exports.abi', f"fw_f 00000001 v=0;func;{'x' * 90}(int16)int32;\n")
        self.kwmod('check', '--keys', other, '--built', built, m, status=1,
                   text=r'here \(0x00000001\)\. The module has `\.\.\.x+\(int32\)int32;`, the firmware `\.\.\.x+\(int16\)int32;`')


@unittest.skipUnless(shutil.which(CC), f'needs {CC}')
class Lines(ModuleCase):
    """The export lines in C sources: what a normal compile makes of them, and what the scan of an image finds."""

    def scan(self, *flags, status=0, text='', out='t', cpu='cortex-m0', drivers=(), order=None, **files):
        """Runs kwmod.py exports on a tree with these files (a_c='...' is a.c) and the lines of h.h. -> exports.json"""
        for name, content in files.items():
            self.write('src/' + re.sub(r'_(c|h|S)$', r'.\1', name), content)
        sources = [self.path('src/' + re.sub(r'_(c|h|S)$', r'.\1', n)) for n in order or files if not n.endswith('_h')]
        cflags = [*FLAGS[cpu], f'-I{ROOT}/include', '-I' + self.path('src'), *flags]
        r = self.kwmod('exports', '--cpu', cpu, '--json', self.path(out + '.json'), '--keys', self.path(out + '.keys'), '--abi-text',
                       self.path(out + '.abi'), '--depfile', self.path(out + '.d'), '--cc', CC, '--cflags-file',
                       self.write('flags', '\n'.join(cflags) + '\n'), '--sources', self.write('list', '\n'.join(sources) + '\n'),
                       *(['--driver-sources', self.write('drivers', '\n'.join(self.path('src/' + d) for d in drivers))] if drivers else []),
                       status=status, text=text)
        self.said = r.stdout
        if status:
            self.assertFalse(os.path.exists(self.path(out + '.json')))
            return None
        with open(self.path(out + '.json'), encoding='utf-8') as f:
            return json.load(f)

    HEADER = '#ifndef H_H\n#define H_H\nint f(int a);\nint g(int a);\nint gone(int a);\n#endif\n'
    HEAD = '#include <kw/kw_export.h>\n#include "h.h"\n'
    A = HEAD + 'KW_EXPORT_HEADER(kernel, "h.h");\nint f(int a) { return a; }\nKW_EXPORT(kernel, f);\n'

    def names(self, d):
        return [e['name'] for e in d['exports']]

    def test_line_of_an_option(self):
        """A line exists exactly when its code does: inside the #if of an option, and in the sources of the image only."""
        b = self.HEAD + '#if OPT\nint g(int a) { return a; }\nKW_EXPORT(ipc, g);\n#endif\nKW_EXPORT_HEADER(ipc, "h.h");\n'
        c = self.HEAD + 'int gone(int a) { return a; }\nKW_EXPORT(kernel, gone);\n'
        files = dict(h_h=self.HEADER, a_c=self.A, b_c=b, c_c=c)
        self.assertEqual(self.names(self.scan('-DOPT=1', order=['a_c', 'b_c'], **files)), ['f', 'g'])
        d = self.scan('-DOPT=0', order=['a_c', 'b_c'], **files)
        self.assertEqual(self.names(d), ['f'])
        self.table(groups='kernel,ipc', text='note: this image has nothing of group ipc')

    def test_record_of_an_export(self):
        d = self.scan(f'-ffile-prefix-map={self.path("src")}=.', h_h=self.HEADER, a_c=self.A + 'KW_EXPORT_ATTR(app, h, f, "nodecl v=2");\n')
        f, h = d['exports']
        self.assertEqual(f, {'name': 'f', 'target': 'f', 'group': 'kernel', 'owner': 'arch-locks', 'file': 'a.c', 'line': 5,
                             'key': '0x' + self.abi()['f'][0], 'v': 0, 'kind': 'func', 'nodecl': False})
        self.assertEqual((h['target'], h['group'], h['v'], h['nodecl'], h['line']), ('f', 'app', 2, True, 6))
        self.assertEqual((d['cpu'], d['format'], d['groups']['kernel']), ('cortex-m0', 1, {'all': True, 'headers': ['h.h']}))

    def test_refused_places(self):
        line = '\nKW_EXPORT(kernel, f);\n'
        self.scan(h_h=self.HEADER.replace('#endif', line + '#endif'), a_c=self.A, status=1, text=r'src/h.h:7: an export line in a file that .*a.c includes')
        self.scan(h_h=self.HEADER, a_c=self.A, drivers=['a.c'], status=1, text=r'src/a.c:3: an export line in the source of a driver')
        self.scan(h_h=self.HEADER, a_c=self.A, b_c='int x;\n', drivers=['b.c'])
        self.scan(h_h=self.HEADER, a_c=self.A, s_S='@ see KW_EXPORT\n')                         # only a comment
            # 주석만 있다
        self.scan(h_h=self.HEADER, a_c=self.A, s_S='KW_EXPORT(kernel, f);\n', status=1, text='s.S: export lines stand in C sources')

    def test_refused_lines(self):
        for line, text in (('KW_EXPORT(kernel, f);', r'a.c:6: f is exported already \(.*a.c:5\)'),
                           ('KW_EXPORT_AS(ipc, f, g);', r'a.c:6: f is exported already'),
                           ('KW_EXPORT(kernal, g);', r"a.c:6: 'kernal' is no group of .*include/kw/kw_export.h"),
                           ('KW_EXPORT(kernel, nope);', r'a.c:6: no included header declares nope'),
                           ('KW_EXPORT_RULE(kernel, const N);', r'a.c:6: the last argument of this export line is not a string'),
                           ('KW_EXPORT_RULE(kernel, "");', r'a.c:6: an export line without text'),
                           ('#error stop', r'a.c: cannot be preprocessed: .*stop')):
            self.scan(h_h=self.HEADER, a_c=self.A + line + '\n', status=1, text=text)

    def test_constants_in_two_files(self):
        """The order of the constants is part of every key of a group, and the order of the sources is that of the image."""
        rule = self.HEAD + 'KW_EXPORT_RULE({}, "const N");\n'
        self.scan('-DN=1', h_h=self.HEADER, a_c=self.A + 'KW_EXPORT_RULE(kernel, "const M");\n', b_c=rule.format('kernel'), status=1,
                  text=r'b.c:3: the constants of group kernel stand in .*a.c:6: write all const rules of a group into one file')
        files = dict(h_h=self.HEADER, a_c=self.A + 'KW_EXPORT_RULE(kernel, "const N");\n', b_c=rule.format('ipc') + 'KW_EXPORT(ipc, g);\n')
        self.scan('-DN=1', **files)
        keys = self.read('t.keys')
        self.scan('-DN=1', order=['b_c', 'a_c'], **files)
        self.assertEqual(self.read('t.keys'), keys)

    def test_view_of_a_module(self):
        """The firmware has f() inline, a module calls it: one line for both, and the key does not see the inline form."""
        plain = 'int f(int a);\n'
        thin = f'#ifdef KW_MODULE_BUILD\n#define THIN\n#else\n#define THIN inline __attribute__((always_inline))\n#endif\nTHIN {plain}' \
            '#ifndef KW_MODULE_BUILD\nTHIN int f(int a) { return a + 1; }\n#endif\n'
        a = self.HEAD + 'KW_EXPORT_HEADER(kernel, "h.h");\n{}\n'
        first = self.scan(h_h=plain, a_c=a.format('int f(int a) { return a; }\nKW_EXPORT(kernel, f);'))
        second = self.scan(h_h=thin, a_c=a.format('KW_EXPORT_THIN(kernel, f);'))
        self.assertEqual(first['exports'][0]['key'], second['exports'][0]['key'])
        # The file with the line holds the real function; a caller has the body in place.
        # 해당 줄이 있는 파일에 실제 함수가 있다. 호출자에는 함수 본문이 인라인으로 들어간다.
        flags = [*WARNINGS, '-std=c11', '-Os', '-ffreestanding', f'-I{ROOT}/include', '-I' + self.path('src')]
        user = self.write('src/user.c', '#include "h.h"\nint user(int a);\nint user(int a) { return f(a) + 1; }\n')
        for cpu in ('cortex-m0', 'cortex-m3'):
            for source, want in ((self.path('src/a.c'), {'f'}), (user, {'user'})):
                self.cc(*FLAGS[cpu], *flags, '-c', source, '-o', self.path('x.o'))
                symbols = [y for y in kwelf.Elf(self.path('x.o')).symbols if y.bind]
                self.assertEqual({y.name for y in symbols}, want)
        self.cc(*flags, '-c', self.path('src/a.c'), '-o', self.path('x.o'), compiler='cc')
        self.scan(h_h='#ifdef KW_MODULE_BUILD\nstruct s { int a; };\n#else\nstruct s { int a, own; };\n#endif\nint f(struct s *p);\n',
                  a_c=a.format('KW_EXPORT(kernel, f);'), out='view')
        self.assertIn('s{a int32;}#4', self.abi('view')['f'][1])

    def test_every_header_that_was_read_is_in_the_depfile(self):
        """Also a private one that decides the #if around a line: else a change there would leave a stale table."""
        files = dict(h_h=self.HEADER, private_h='#define OPT 1\n', deep_h='typedef int deep_t;\n',
                     a_c='#include "private.h"\n' + self.A.replace('KW_EXPORT(kernel, f);', '#if OPT\nKW_EXPORT(kernel, f);\n#endif'))
        files['h_h'] = files['h_h'].replace('int f', '#include "deep.h"\nint f')
        self.scan(**files)
        dep = self.read('t.d').decode()
        self.assertTrue(dep.startswith(self.path('t.json:')))
        for name in ('src/a.c', 'src/private.h', 'src/h.h', 'src/deep.h'):
            self.assertIn(' ' + self.path(name), dep)
        self.assertIn(f'{ROOT}/include/kw/kw_export.h', dep)
        self.assertNotIn('kwabi_', dep)                                             # the files that the tool writes itself
            # 도구가 직접 쓰는 파일
        files['private_h'] = '#define OPT 0\n'
        self.assertEqual(self.names(self.scan(**files)), [])

    def test_groups_of_the_header(self):
        """The tool reads every enumerator, and each one has an owner."""
        d = self.scan(h_h=self.HEADER, a_c=self.A)
        self.assertEqual(list(d['groups']), re.findall(r'(?m)^ +KW_XG_(\w+)', tree_text('include/kw/kw_export.h')))
        self.assertEqual([g for g, x in d['groups'].items() if not x['all']], ['libgcc64', 'libgcc64s'])
        self.assertNotIn('', {owner for _, owner, _ in kwmod.GROUP.findall(tree_text('include/kw/kw_export.h'))})

    def test_a_normal_compile(self):
        """Every form of a line compiles to nothing, and the compiler refuses a wrong group and an undeclared name."""
        lines = '''KW_EXPORT_HEADER(kernel, "h.h");
KW_EXPORT_RULE(kernel, "const N");
int f(int a) { return a; }
KW_EXPORT(kernel, f);
KW_EXPORT_AS(ipc, other, f);
int v[3];
KW_EXPORT_ATTR(app, v, v, "data v=1");
KW_EXPORT(app, v);
'''
        self.write('h.h', self.HEADER)
        flags = [*WARNINGS, '-Wredundant-decls', '-std=c11', '-Os', '-ffreestanding', f'-I{ROOT}/include', '-I' + self.dir.name, '-c']
        for compiler, cpu in ((CC, FLAGS['cortex-m0']), (CC, FLAGS['cortex-m7f']), ('cc', [])):
            o = self.path('x.o')
            self.cc(*cpu, *flags, self.write('x.c', self.HEAD + lines), '-o', o, compiler=compiler)
            with_lines = self.read('x.o')
            blank = re.sub(r'(?m)^KW_EXPORT.*', '', lines)
            self.cc(*cpu, *flags, self.write('x.c', self.HEAD + blank), '-o', o, compiler=compiler)
            self.assertEqual(self.read('x.o'), with_lines)
            for bad, text in (('KW_EXPORT(kernal, f);', 'KW_XG_kernal'), ('KW_EXPORT_AS(kernal, x, f);', 'KW_XG_kernal'),
                              ('KW_EXPORT_RULE(kernal, "const N");', 'KW_XG_kernal'), ('KW_EXPORT(kernel, nope);', 'nope'),
                              ('KW_EXPORT_AS(kernel, x, nope);', 'nope'), ('KW_EXPORT_THIN(kernel, nope);', 'nope')):
                self.cc(*cpu, *flags, self.write('x.c', self.HEAD + lines + bad + '\n'), '-o', o, compiler=compiler, status=1, text=text)

    def test_table(self):
        """Which exports the table of the image holds."""
        source = self.HEAD + ''.join(f'KW_EXPORT_HEADER({g}, "h.h");\n' for g in ('kernel', 'ipc')) + \
            'KW_EXPORT(kernel, f);\nKW_EXPORT(ipc, g);\nKW_EXPORT_AS(ipc, gone, g);\nKW_EXPORT_ATTR(libgcc64, __aeabi_uldivmod, __aeabi_uldivmod, "nodecl");\n'
        self.scan(h_h=self.HEADER, a_c=source)
        keys = {n: int(k, 16) for n, (k, _) in self.abi().items()}

        def held(*more, groups='ALL', text=''):
            self.table('t', *more, groups=groups, text=text)
            c = self.read('t.c').decode()
            self.cc(*FLAGS['cortex-m0'], *WARNINGS, '-std=c11', f'-I{ROOT}/include', '-I' + self.path('src'), '-c', self.path('t.c'), '-o',
                    self.path('t.o'))
            found = {int(k, 16) for k in re.findall(r'\{ 0x(\w{8})u,', c)}
            self.assertIn(f'kw_export_count = {len(found)}u;', c)
            return {n for n, k in keys.items() if k in found}

        self.assertEqual(held(text='not in the table, but in the SDK: group libgcc64'), {'f', 'g', 'gone'})
        self.assertEqual(held(groups='ALL,libgcc64'), {*keys})
        self.assertEqual(held(groups='ipc,watchdog', text='note: this image has nothing of group watchdog'), {'g', 'gone'})
        self.assertIn('#include "h.h"', self.read('t.c').decode())
        self.assertEqual(held(groups='kernel'), {'f'})
        self.assertNotIn('#include "h.h"', self.read('t.c').decode())                   # only the groups with an alias
            # 별칭이 있는 그룹만
        self.assertEqual(held(groups=''), set())
        self.table(groups='kernel,kernal', status=1, text="'kernal' is no group: ALL kernel ipc")

    def test_table_for_modules(self):
        """EXPORTS_FOR: exactly what the module files import."""
        header = 'int fw_f(int x);\nextern int fw_v, fw_a[4];\nint fw_w(void);\nint fw_n(void);\n'
        source = '#include <kw/kw_export.h>\nKW_EXPORT_HEADER(app, "h.h");\n' + \
            ''.join(f'KW_EXPORT_ATTR({g}, {n}, {n}, "{a}");\n' for g, n, a in (('app', 'fw_f', ''), ('app', 'fw_v', 'data'), ('app', 'fw_a', 'data'),
                                                                                 ('ipc', 'fw_w', '')))
        self.scan(h_h=header, a_c=source)
        self.module('cortex-m0', DRIVER, keys=self.path('t.keys'))
        os.rename(self.path('m.kwm'), self.path('one.kwm'))
        self.module('cortex-m0', 'static int in(void) { return fw_a[1] + (fw_w ? fw_w() : 0) + (fw_n ? 1 : 0); }\n'
                                             'KW_MODULE("m", 1, in, 0);\n', keys=self.path('t.keys'))
        os.rename(self.path('m.kwm'), self.path('two.kwm'))

        def held(*files, groups='ALL', **kw):
            self.table('t', '--for', ','.join(self.path(f) for f in files), groups=groups, **kw)
            return set(re.findall(r'\}, +/\* (\w+)', self.read('t.c').decode()))

        self.assertEqual(held('one.kwm'), {'fw_f'})
        self.assertEqual(held('one.kwm', 'two.kwm'), {'fw_f', 'fw_a', 'fw_w'})           # and not fw_v, which nobody imports
            # 아무도 임포트하지 않는 fw_v는 제외한다
        self.assertEqual(held('one.kwm', 'two.kwm', groups='app'), {'fw_f', 'fw_a'})     # a weak import may stay out
            # 약한 임포트는 빠져도 된다
        held('one.kwm', groups='ipc', status=1, text='one.kwm: imports fw_f of group app, which EXPORTS does not name')
        self.scan(h_h=header.replace('int fw_f(int x)', 'int fw_f(short x)'), a_c=source)
        held('one.kwm', status=1, text=r'one.kwm: import 0x\w{8} is no export of this image')
        self.scan(h_h=header, a_c=source, cpu='cortex-m3')
        held('one.kwm', status=1, text='one.kwm: made for another CPU than cortex-m3')
        self.write('two.kwm', self.read('one.kwm')[:-2])
        held('two.kwm', status=1, text='two.kwm: damaged')


# One call of an import in each of two functions of their own; f2() is a function of the module.
# 별도의 두 함수에서 임포트를 각각 한 번 호출한다. f2()는 모듈의 함수다.
TWO = '''int one(int x);
int two(int x);
int one(int x) { return fw_f(x) + 1; }
int two(int x) { return fw_f(x) + 2; }
static int in(void) { return one(3); }
KW_MODULE("m", 1, in, 0);
'''


@unittest.skipUnless(shutil.which(CC), f'needs {CC}')
class Literals(ModuleCase):
    """A call of an import loads its address from a literal of the caller and branches there with BLX."""
    LOAD_AND_BLX = re.compile(rb'(?s)(.)[\x48-\x4f](?:..){0,3}?[\x80-\xb8]\x47')     # ldr rN, [pc, #n] ... blx rN, rN < 8
        # ldr rN, [pc, #n] ... blx rN에서 rN < 8이다

    def imports(self, m):
        return {key: (slot, [word for _, word in sites]) for slot, key, sites in m.imports}

    def test_one_literal(self):
        for cpu in ('cortex-m0', 'cortex-m3'):
            m = self.module(cpu, 'static int in(void) { return fw_f(1) + 1; }\nKW_MODULE("m", 1, in, 0);\n')
            self.assertEqual(self.stubs.stdout.strip(), 'stubs: 0 veneers, 0 slots, 1 literals')
            (slot, key, sites), = m.imports
            self.assertEqual((key, sites, len(m.base)), (id_of('fw_f'), [], 0))
            self.assertEqual(struct.unpack_from('<I', m.data, 40 + slot)[0], key)
            self.assertLess(slot, m.text)
            code = m.data[40:40 + slot]
            call = self.LOAD_AND_BLX.search(code)
            self.assertTrue(call, code.hex())
            self.assertEqual(((call.start() + 4) & ~3) + 4 * call[1][0], slot)      # the literal that the call loads is the slot
                # 호출할 때 읽는 리터럴이 slot이다
            self.assertEqual(m.image, slot + 4)                                     # and nothing else is in the image
                # 이미지에는 그 외에 아무것도 없다

    def test_two_literals_in_two_functions(self):
        for cpu in ('cortex-m0', 'cortex-m3'):
            m = self.module(cpu, TWO)
            slot, words = self.imports(m)[id_of('fw_f')]
            self.assertEqual((words, m.image % 4), ([0], 0))
            self.assertLess(slot, m.imports[0][2][0][0])                            # the first word is the slot
                # 첫 번째 워드가 slot이다

    def test_veneer_and_literal_for_one_name(self):
        """Hand-written assembly branches to the import: its veneer has the slot, and the literals of the C calls follow it."""
        for cpu in ('cortex-m0', 'cortex-m3'):
            m = self.module(cpu, TWO + '__asm__(".text\\n.thumb_func\\n.global asm_call\\nasm_call: push {r4, lr}\\n bl fw_f\\n'
                                       ' pop {r4, pc}\\n");\n')
            self.assertEqual(self.stubs.stdout.strip(), 'stubs: 1 veneers, 0 slots, 0 literals')
            elf = kwelf.Elf(self.path('m.elf'))
            self.assertEqual(self.imports(m), {id_of('fw_f'): (elf.symbol('__kwi_fw_f'), [0, 0])})

    def test_only_words_with_an_addend(self):
        m = self.module('cortex-m0', 'int *volatile p[] = { &fw_a[1], &fw_a[3] };\n' + DRIVER)
        self.assertEqual(self.stubs.stdout.strip(), 'stubs: 0 veneers, 1 slots, 1 literals')
        slot, words = self.imports(m)[id_of('fw_a')]
        self.assertEqual((slot, words), (kwelf.Elf(self.path('m.elf')).symbol('__kwi_fw_a'), [4, 12]))
        self.assertLess(slot, m.text)

    def test_import_named_through_its_slot(self):
        """KW_IMPORTED() and KW_DATA() read the word __kwi_NAME in C, so it must exist; a call goes through its literal."""
        m = self.module('cortex-m0', 'KW_IMPORT_DATA(int, fw_v);\n'
                        'static int in(void) { return KW_IMPORTED(fw_w) ? fw_w() + KW_DATA(fw_v) : 0; }\nKW_MODULE("m", 1, in, 0);\n')
        self.assertEqual(self.stubs.stdout.strip(), 'stubs: 0 veneers, 2 slots, 0 literals')
        elf = kwelf.Elf(self.path('m.elf'))
        self.assertEqual(self.imports(m), {id_of('fw_w') & ~1: (elf.symbol('__kwi_fw_w'), [0]),
                                           id_of('fw_v'): (elf.symbol('__kwi_fw_v'), [])})

    def link_with(self, source, **symbols):
        """Links API + source for Cortex-M0 with absolute symbols in the place of the stubs."""
        o = self.compile('cortex-m0', API + source)
        own = self.write('own.S', ''.join(f'.global {n}\n.set {n}, {v}\n' for n, v in symbols.items()))
        self.cc(*FLAGS['cortex-m0'], '-nostdlib', '-nostartfiles', '-Wl,-q', '-Wl,-e,0', f'-Wl,-T{ROOT}/scripts/kwmod.ld', o, own,
                '-o', self.path('m.elf'))

    def test_absolute_symbol_without_a_key(self):
        source = 'extern int nowhere;\nint *volatile p = &nowhere;\nstatic int in(void) { return *p; }\nKW_MODULE("m", 1, in, 0);\n'
        self.link_with(source, nowhere=0x100)
        self.pack('cortex-m0', status=1, text="reference to something outside the module at .data.*'nowhere'")
        self.link_with(source, nowhere=0, __kwk_nowhere=0x1235)                     # with a key it is an import
            # 키가 있으면 임포트다
        self.assertEqual(self.imports(self.pack('cortex-m0')), {0x1235: (mock.ANY, [])})

    def test_stubs_of_another_object(self):
        """The object changed behind the back of the stubs: every word has an addend now."""
        self.link_with('int *volatile p = &fw_a[1];\n' + DRIVER, fw_a=0, __kwk_fw_a=id_of('fw_a'), fw_f=0, __kwk_fw_f=id_of('fw_f'))
        self.pack('cortex-m0', status=1, text="no word can hold the key of import 'fw_a'")

    def test_file_with_veneers(self):
        """A file made before calls went through literals has the same format: every reader takes it."""
        sizes = {}
        for cpu in ('cortex-m0', 'cortex-m3'):
            for extra in (VENEERS, ()):
                m = self.module(cpu, TWO, extra=extra)
                self.kwmod('check', '--keys', self.path('k.keys'), self.path('m.kwm'), text='m.kwm: ok')
                self.assertEqual([key for _, key, _ in m.imports], [id_of('fw_f')])
                sizes[cpu, bool(extra)] = m.image
        self.assertLess(sizes['cortex-m0', False], sizes['cortex-m0', True])

    def test_switch_helper_keeps_its_veneer(self):
        """__gnu_thumb1_case_uqi finds its table through LR: it is reached by BL whatever the option says."""
        source = 'static int in(void) { switch (fw_v) {' + ''.join(f' case {i}: return fw_f({i * i % 7});' for i in range(9)) + \
            ' } return fw_v / 3; }\nKW_MODULE("m", 1, in, 0);\n'
        helpers = {n: 'func' for n in ('__gnu_thumb1_case_uqi', '__gnu_thumb1_case_sqi', '__gnu_thumb1_case_uhi', '__gnu_thumb1_case_shi',
                                       '__aeabi_idiv', '__aeabi_idivmod')}
        m = self.module('cortex-m0', source, keys=self.keys('cortex-m0', KEYS | helpers), extra=['-fno-tree-switch-conversion'])
        self.assertIn('stubs: 1 veneers, 0 slots', self.stubs.stdout)
        self.assertIn(id_of('__aeabi_idiv'), self.imports(m))
        case = next(id_of(n) for n in helpers if 'case' in n and id_of(n) in self.imports(m))
        self.assertEqual(m.data[40 + self.imports(m)[case][0] - 4:][:2], bytes.fromhex('fc46'))       # mov ip, pc
            # mov ip, pc 명령


FIRMWARE = '''include kw/kw.h
const KW_CFG_TICK_HZ
kw_mutex_init
kw_mutex_lock
kw_mutex_unlock
kw_thread_sleep
kw_tick_get
include kw/kw_shell.h
kw_shell_printf
kw_shell_register
kw_shell_unregister
include modhost.h
demo_dev_register
demo_dev_unregister
demo_report
'''


@unittest.skipUnless(shutil.which(CC), f'needs {CC}')
class Samples(ModuleCase):
    """samples/modules/, compiled against the public headers of the tree and the keys of a firmware with modhost.h."""
    NAMES = {'hello_drv': 'hello', 'shellcmd_drv': 'shellcmd', 'counter_app': 'counter'}

    def firmware(self, cpu, out='t', cflags=()):
        self.exports('', FIRMWARE, cpu=cpu, out=out, cflags=[*image_cflags(cpu), f'-I{ROOT}/samples/modhost', *cflags])
        return self.path(out + '.keys')

    def sample(self, cpu, name, keys, extra=()):
        source = tree_text(f'samples/modules/{name}.c')
        o = self.path(name + '.o')
        self.cc(*image_cflags(cpu), *WARNINGS, *MODULE_CFLAGS, f'-I{ROOT}/samples/modhost', *extra, '-c',
                self.write(name + '.c', source), '-o', o)
        self.link(cpu, o, keys=keys)
        plain = () if re.search(r'^KW_(MODULE|APP)\(', source, re.M) else ('--type', 'app', '--name', self.NAMES[name], '--stack', '1024')
        return self.pack(cpu, *plain)

    def test_every_kind(self):
        for cpu in FLAGS:
            keys = self.firmware(cpu)
            for name, module in self.NAMES.items():
                m = self.sample(cpu, name, keys)
                self.assertEqual((m.cpu, m.name, m.fault, m.type), (NUMBERS[cpu][1], module, None, 2 if name == 'counter_app' else 1))
                self.kwmod('check', '--keys', keys, self.path('m.kwm'))
                if name == 'hello_drv':
                    self.assertGreaterEqual({key for _, key, _ in m.imports},
                                            {int(self.abi()[n][0], 16) for n in ('kw_mutex_lock', 'kw_tick_get', 'demo_dev_register')})

    def lines_of_the_tree(self, cpu, out, *cflags):
        """The export lines of kernel, libraries, shell, loader and samples/modhost as an image of all of them has them."""
        folders = ('kernel', 'arch/common', 'lib/libc', 'lib/libgcc', 'subsys/shell', 'subsys/module', 'samples/modhost')
        sources = [os.path.join(ROOT, d, f) for d in folders for f in sorted(os.listdir(os.path.join(ROOT, d))) if f.endswith('.c')]
        self.write('soc/kw_soc.h', '/* what the preprocessor asks a chip for */\n#define KW_SOC_HAS_GLOBAL_MONITOR 1\n')
        flags = [*image_cflags(cpu), '-DKW_DT_IRQ_PRIO_BITS=3', '-DKW_DT_IRQ_LINES=32', '-I' + self.path('soc'),
                 *(f'-I{ROOT}/{d}' for d in ('kernel', 'samples/modhost', 'third_party/littlefs')), *cflags]
        r = self.kwmod('exports', '--cpu', cpu, '--json', self.path(out + '.json'), '--keys', self.path(out + '.keys'), '--abi-text',
                       self.path(out + '.abi'), '--cc', CC, '--cflags-file', self.write('flags', '\n'.join(flags) + '\n'),
                       '--sources', self.write('list', '\n'.join(sources) + '\n'))
        self.assertNotIn('abi-', r.stdout)                              # each note has its answer in a line
            # 각 주석에 대응하는 줄이 있다
        return self.abi(out)

    def test_lines_of_the_tree(self):
        """They compile and name declared functions for every kind; the samples find all their imports among them."""
        for cpu in FLAGS:
            have = self.lines_of_the_tree(cpu, 't')
            self.assertLess({'kw_thread_notify', 'kw_timer_start', 'kw_atomic_rmw', 'kw_heap_alloc', 'memcpy', 'kw_shell_printf', 'demo_report', 'kw_mod_ref', 'kw_app_exit'}, set(have))
            self.assertNotIn('exit', have)
            self.assertNotIn('kw_mod_load', have)                       # nor any other call that runs a thread in the loader
                # 로더에서 스레드를 실행하는 다른 호출도 제외한다
            self.assertEqual('__aeabi_uidiv' in have, cpu.startswith('cortex-m0'))
            for name in self.NAMES:
                self.sample(cpu, name, self.path('t.keys'))
                self.kwmod('check', '--keys', self.path('t.keys'), self.path('m.kwm'))

    def test_number_of_cores_is_in_no_key(self):
        """One core or several, whatever lock backend: the same module files."""
        one = self.lines_of_the_tree('cortex-m3', 'one')
        two = self.lines_of_the_tree('cortex-m3', 'two', '-UKW_CFG_NUM_CORES', '-DKW_CFG_NUM_CORES=2', '-UKW_CFG_ATOMIC_BACKEND',
                                     '-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE')
        self.assertEqual(one, two)

    def test_other_firmware(self):
        """The file outlives a firmware with other options, until something that its imports use changes."""
        keys = self.firmware('cortex-m0')
        self.sample('cortex-m0', 'shellcmd_drv', keys)
        self.kwmod('check', '--keys', self.firmware('cortex-m0', 'new', ['-DKW_CFG_MAX_THREADS=9']), self.path('m.kwm'))
        self.kwmod('check', '--keys', self.firmware('cortex-m0', 'hz', ['-DKW_CFG_TICK_HZ=100']), self.path('m.kwm'), status=1,
                   text='is not exported')

    def test_same_input_same_bytes(self):
        """Two directories, with debug information that names them."""
        results, top = [], self.dir
        for name in ('one', 'another directory'):
            where = self.path(name)
            os.mkdir(where)
            with mock.patch.object(self, 'path', lambda n, where=where: os.path.join(where, n)):
                have = {}
                for cpu in ('cortex-m0', 'cortex-m7f'):
                    keys = self.firmware(cpu)
                    for sample in self.NAMES:
                        self.sample(cpu, sample, keys, ['-g'])
                        have |= {(cpu, sample, n): self.read(n) for n in ('m.kwm', 's.S')}
                    have |= {(cpu, n): self.read(n) for n in ('t.c', 't.keys', 't.abi')}
                have['object'] = self.read('hello_drv.o')
            results.append(have)
        self.assertIs(self.dir, top)
        self.assertNotEqual(results[0].pop('object'), results[1].pop('object'))     # the directories do show in the input
            # 입력에는 디렉터리가 나타난다
        self.assertEqual(results[0], results[1])


class OldFormat(Case):
    def test_old_file_is_refused(self):
        body = bytes(48)
        old = struct.pack('<7I', 0x314D574B, 0x1234, len(body), 0, 0, 0, 32 + len(body))
        old += struct.pack('<I', zlib.crc32(old + bytes(4) + body)) + body
        path, keys = self.write('old.kwm', old), self.write('k', 'kwkeys 1 cpu=cortex-m3 tagalg=1\n')
        text = 'old.kwm: a module file of the old format KWM1.*build the module again'
        self.kwmod('info', path, status=1, text=text)
        self.kwmod('check', '--keys', keys, path, status=1, text=text)
        for data, text in ((b'', 'not a module file'), (b'KW' + bytes(42), 'module file of format 0; this tool reads format 2'),
                           (b'\x7fELF' + bytes(60), 'not a module file')):
            self.kwmod('info', self.write('x.kwm', data), status=1, text=text)


def rv_elf(etype, text, data, relocs, symbols, info=b'', flags=1, rela=True):
    """An RV32 file. relocs: (section, offset, type, symbol, addend); symbols: {name: (section, 'abs' or None, value, bind, type)}"""
    names = ['.text', '.data', '.bss', '.kwm.info']
    number = {name: i for i, name in enumerate(names, 1)}
    addr = dict.fromkeys(names, 0)
    if etype == 2:
        addr = {'.text': 0, '.data': len(text), '.bss': len(text) + len(data), '.kwm.info': 0xF0000000}
    table, strings, index = [bytes(16)], b'\0', {}
    for name, (where, value, bind, kind) in symbols.items():
        index[name] = len(table)
        table.append(struct.pack('<IIIBBH', len(strings), value, 0, bind << 4 | kind, 0, 0xFFF1 if where == 'abs' else number.get(where, 0)))
        strings += name.encode() + b'\0'
    headers, blob, shstr = [bytes(40)], bytearray(52), b'\0'

    def add(name, kind, fl, at, content, link=0, target=0, entry=0):
        nonlocal shstr
        headers.append(struct.pack('<10I', len(shstr), kind, fl, at, len(blob), len(content), link, target, 4, entry))
        shstr += name.encode() + b'\0'
        blob.extend(content + bytes(-len(content) % 4))

    for name, kind, fl, content in (('.text', 1, 6, text), ('.data', 1, 3, data), ('.bss', 8, 3, b''), ('.kwm.info', 1, 0, info)):
        add(name, kind, fl, addr[name], content)
    symtab = 5 + len({r[0] for r in relocs})
    for name in names:
        records = [struct.pack('<II', addr[name] + at, index[symbol] << 8 | kind) + (struct.pack('<i', addend) if rela else b'')
                   for where, at, kind, symbol, addend in relocs if where == name]
        if records:
            add(('.rela' if rela else '.rel') + name, 4 if rela else 9, 0, 0, b''.join(records), symtab, number[name], 12 if rela else 8)
    add('.symtab', 2, 0, 0, b''.join(table), symtab + 1, 1, 16)
    add('.strtab', 3, 0, 0, strings)
    headers.append(struct.pack('<10I', len(shstr), 3, 0, 0, len(blob), len(shstr) + 10, 0, 0, 1, 0))
    blob += shstr + b'.shstrtab\0'
    blob += bytes(-len(blob) % 4)
    blob[:52] = b'\x7fELF\1\1\1' + bytes(9) + struct.pack('<HHIIIIIHHHHHH', etype, 243, 1, 0, 0, len(blob), flags, 52, 0, 0, 40,
                                                          len(headers), len(headers) - 1)
    return bytes(blob + b''.join(headers))


class RiscV(Case):
    INFO = struct.pack('<16sIHHIIII', b'rv', 1, 1, 0, 0, 0, 0, 0)
    INIT = ('.kwm.info', 28, 1, 'in', 0)
    SYMBOLS = {'__kwm_text_end': ('.text', 64, 1, 0), 'in': ('.text', 0, 0, 2), 'loc': ('.data', 68, 0, 1), 'fn': ('.text', 32, 1, 2),
               '__kwi_fn': ('.text', 44, 1, 0), 'dat': ('.text', 48, 1, 0), '__kwi_dat': ('.text', 48, 1, 0), 'undef': (None, 0, 1, 0),
               'absy': ('abs', 0, 1, 0)}

    def elf(self, *relocs, **kw):
        text = bytearray(64)
        struct.pack_into('<II', text, 44, 0x11, 0x2223)             # the slots of fn and dat
            # fn과 dat의 slot
        return self.write('m.elf', rv_elf(2, bytes(text), struct.pack('<II', 68, 0), relocs, self.SYMBOLS, self.INFO, **kw))

    def pack(self, elf, status=0, text=''):
        self.kwmod('pack', '--cpu', 'rv32imc', '-o', self.path('m.kwm'), elf, status=status, text=text)

    def test_accepted_relocations(self):
        self.pack(self.elf(self.INIT, ('.data', 0, 1, 'loc', 0), ('.data', 4, 1, 'fn', 8), ('.text', 4, 19, 'fn', 0),
                           ('.text', 12, 23, '__kwi_fn', 0), ('.text', 16, 24, 'in', 0), ('.text', 20, 51, 'in', 0),
                           ('.text', 24, 23, 'loc', 0), ('.text', 28, 17, 'in', 0), ('.text', 30, 45, 'fn', 0), ('.text', 60, 35, 'loc', 0)))
        m = kwmod.Kwm(self.path('m.kwm'))
        self.assertEqual((m.cpu, m.base, m.imports, m.entry), (0x10, [(64, 68)], [(44, 0x11, [(68, 8)]), (48, 0x2223, [])], 0))

    def test_refused_relocations(self):
        for record, text in ((('.text', 4, 23, 'fn', 0), r'use KW_IMPORT_ADDR\(\)'), (('.text', 4, 23, 'dat', 0), r'KW_DATA\(\)'),
                             (('.text', 4, 57, 'dat', 0), r'KW_DATA\(\)'), (('.text', 4, 26, 'loc', 0), 'type 26'),
                             (('.text', 4, 27, 'loc', 0), '-mcmodel=medany'), (('.text', 4, 47, 'loc', 0), '--no-relax'),
                             (('.text', 4, 20, 'loc', 0), 'type 20'), (('.text', 4, 19, 'undef', 0), 'outside the module'),
                             (('.text', 4, 23, 'absy', 0), 'outside the module'), (('.data', 4, 1, 'undef', 0), 'outside the module'),
                             (('.data', 2, 1, 'loc', 0), 'not aligned'), (('.data', 8, 1, 'loc', 0), 'outside the image'),
                             (('.text', 44, 1, 'loc', 0), 'two fix-ups')):
            self.pack(self.elf(self.INIT, record), 1, text)
        self.pack(self.elf(self.INIT, ('.text', 4, 19, 'fn', 0), rela=False), 1, 'wrong form')
        self.pack(self.elf(self.INIT, flags=0x9), 1, 'float ABI')
        self.pack(self.elf(), 1, r'no init\(\) or main\(\)')

    def test_text_of_the_stubs(self):
        o = self.write('a.o', rv_elf(1, bytes(64), b'', [('.text', 0, 19, 'fw_f', 0), ('.text', 8, 23, '__kwi_fw_v', 0)],
                                     {'fw_f': (None, 0, 1, 0), '__kwi_fw_v': (None, 0, 1, 0)}))
        keys = self.write('k', 'kwkeys 1 cpu=rv32imc tagalg=1\n00000011 func fw_f\n00000013 data fw_v\n')
        self.kwmod('stubs', '--cpu', 'rv32imc', '--keys', keys, '-o', self.path('s.S'), o)
        s = self.read('s.S').decode()
        self.assertIn('fw_f:\n1:\tauipc\tt1, %pcrel_hi(__kwi_fw_f)\n\tlw\tt1, %pcrel_lo(1b)(t1)\n\tjr\tt1\n', s)
        self.assertIn('fw_v:\n__kwi_fw_v:\n\t.word 0x00000013', s)
        self.assertNotIn('thumb', s)


class Damaged(ModuleCase):
    """Damaged input ends in a message and exit status 1, or it is harmless; never in an exception, and never in much
    time or memory. All in this process: an exception that leaves main() fails the test."""
    ROUNDS = 400

    def setUp(self):
        super().setUp()

        def too_long(*_):
            raise AssertionError('more than 60 s of CPU time')

        old = signal.signal(signal.SIGPROF, too_long)
        signal.setitimer(signal.ITIMER_PROF, 60)
        self.addCleanup(signal.signal, signal.SIGPROF, old)
        self.addCleanup(signal.setitimer, signal.ITIMER_PROF, 0)

    def tearDown(self):
        peak = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss * (1 if sys.platform == 'darwin' else 1024)
        self.assertLess(peak, 1 << 30)
        super().tearDown()

    def mutants(self, good, seed, words=()):
        """Flipped bits, foreign bytes, extreme words (half of them at the places `words`), truncations, repeated parts."""
        rng, extreme = random.Random(seed), (0, 1, 3, 0x7F, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFF0, 0xFFFFFFFF, len(good))
        for i in range(self.ROUNDS):
            d = bytearray(good)
            for _ in range(rng.choice((1, 1, 2, 8))):
                at = rng.randrange(len(d))
                if i % 4 == 0:
                    d[at] ^= 1 << rng.randrange(8)
                elif i % 4 == 1:
                    d[at] = rng.randrange(256)
                else:
                    at = rng.choice(words) if words and rng.random() < 0.5 else at & ~3
                    value = rng.choice(extreme) & 0xFFFFFFFF
                    d[at:at + 4] = struct.pack('<I', value)[:len(d) - at]
            if i % 10 == 9:
                cut = rng.randrange(len(d))
                d = d[:cut] if i % 20 == 9 else d[:cut] + d[cut // 2:]
            yield bytes(d)

    def run_mutants(self, name, good, seed, *commands, words=(), seal=None):
        """-> how often the first command accepted a mutant, and how often it refused one"""
        path, count = self.path(name), [0, 0]
        for d in self.mutants(good, seed, words):
            self.write(name, seal(d) if seal else d)
            for n, command in enumerate(commands):
                status = self.run_in_process(kwmod, *command, path)
                self.assertIn(status, (0, 1))
                if n == 0:
                    count[status] += 1
        return count

    @staticmethod
    def places(good):
        """Every word of the section table, the symbol table and the relocation tables of an ELF file."""
        elf = kwelf.Elf('x', good)
        start, count = struct.unpack_from('<I', good, 32)[0], struct.unpack_from('<H', good, 48)[0]
        spans = [(start, 40 * count)] + [(s.offset, s.size) for s in elf.sections if s.type in (kwelf.SHT_SYMTAB, kwelf.SHT_REL, kwelf.SHT_RELA)]
        return [at for first, size in spans for at in range(first, first + size, 4)]

    def riscv(self):
        """A module and an object without any compiler."""
        case = RiscV
        text = struct.pack('<16I', *(0x11 if i == 11 else 0x2223 if i == 12 else 0 for i in range(16)))
        elf = rv_elf(2, text, struct.pack('<II', 68, 0), [case.INIT, ('.data', 0, 1, 'loc', 0), ('.data', 4, 1, 'fn', 8),
                                                          ('.text', 12, 23, '__kwi_fn', 0)], case.SYMBOLS, case.INFO)
        o = rv_elf(1, bytes(64), b'', [('.text', 0, 19, 'fw_f', 0), ('.text', 8, 23, '__kwi_fw_v', 0)],
                   {'fw_f': (None, 0, 1, 0), '__kwi_fw_v': (None, 0, 1, 0), 'weak': (None, 0, 2, 0)})
        keys = self.write('rv.keys', 'kwkeys 1 cpu=rv32imc tagalg=1\n00000011 func fw_f\n00000013 data fw_v\n00002223 data x\n')
        return elf, o, keys

    def module_files(self, elf, cpu, keys):
        self.assertEqual(self.run_in_process(kwmod, 'pack', '--cpu', cpu, '-o', self.path('good.kwm'), self.write('good.elf', elf)), 0)
        good = self.read('good.kwm')
        commands = (('check', '--keys', keys), ('info', '--keys', keys))
        self.assertEqual(self.run_in_process(kwmod, *commands[0], self.path('good.kwm')), 0)
        accepted, refused = self.run_mutants('x.kwm', good, 1, *commands)
        self.assertLess(accepted, 20)                               # words replaced by their own value
            # 원래 값으로 교체한 워드들

        def seal(d):                                                # a correct CRC lets every field through to the later checks
            # CRC가 맞으면 모든 필드가 후속 검사로 넘어간다
            return d[:-4] + struct.pack('<I', zlib.crc32(d[:-4]))

        accepted, refused = self.run_mutants('x.kwm', good, 2, *commands, words=range(0, 40, 4), seal=seal)
        self.assertGreater(refused, self.ROUNDS // 4)

    def objects(self, elf, o, cpu, keys):
        pack, stubs = ('pack', '--cpu', cpu, '-o', self.path('x.kwm')), ('stubs', '--cpu', cpu, '--keys', keys, '-o', self.path('x.S'))
        self.assertGreater(self.run_mutants('x.elf', elf, 3, pack, words=self.places(elf))[1], self.ROUNDS // 4)
        self.assertGreater(self.run_mutants('x.o', o, 4, stubs, words=self.places(o))[1], self.ROUNDS // 10)

    def test_riscv_files(self):
        elf, o, keys = self.riscv()
        self.module_files(elf, 'rv32imc', keys)
        self.objects(elf, o, 'rv32imc', keys)

    @unittest.skipUnless(shutil.which(CC), f'needs {CC}')
    def test_arm_files(self):
        keys = self.keys('cortex-m0')
        self.module('cortex-m0', 'static int d = 4;\nint *volatile p[] = { &fw_a[3], &fw_v, &d };\n'
                                 'static int in(void) { return *p[0] + fw_f(2) + (fw_w ? fw_w() : 0); }\nKW_MODULE("m", 1, in, 0);\n', keys=keys)
        elf, o = self.read('m.elf'), self.read('m.o')
        self.module_files(elf, 'cortex-m0', keys)
        self.objects(elf, o, 'cortex-m0', keys)

    def test_text_files_and_archives(self):
        _, o, keys = self.riscv()
        with open(keys, 'rb') as f:
            good = f.read()
        self.run_mutants('x.keys', good, 5, ('abidiff', keys), ('abidiff', self.path('x.keys')))
        # What the preprocessor leaves of export lines, read by the parser of the scan and by that of the lines.
        # 전처리 후 남은 내보내기 줄을 스캔 파서와 줄 파서로 읽는다.
        lines = ['include h.h', 'const N M', 'opaque x', 'f = g v=3 uses=a,b', 'v = v data', 'w = w nodecl']
        text = ''.join(f'int a{n};\n__kw_export__ "a \\"b.c" {n} "kernel" " " "{line}" ;\n' for n, line in enumerate(lines))
        count = [0, 0]
        for d in (text.encode(), *self.mutants(text.encode(), 6)):
            try:
                groups = {}
                for group, item, path, n in kwmod.markers(d.decode('latin-1'), 'a.c'):
                    groups.setdefault(group, []).append((item, path, n))
                kwmod.Manifests(groups)
                count[0] += 1
            except kwmod.Fail:
                count[1] += 1
        self.assertGreater(min(count), self.ROUNDS // 20)
        table = {'format': 1, 'cpu': 'rv32imc', 'groups': {'kernel': {'all': True, 'headers': ['h.h']}}, 'exports': [
            {'name': n, 'target': t, 'group': 'kernel', 'key': k, 'nodecl': False} for n, t, k in (('fw_f', 'x', '0x00000011'), ('v', 'v', '0x00000013'))]}
        command = ('table', '--groups', 'ALL', '-o', self.path('x.c'), '--json')
        self.assertEqual(self.run_in_process(kwmod, *command, self.write('x.json', json.dumps(table))), 0)
        self.assertGreater(self.run_mutants('x.json', json.dumps(table).encode(), 8, command)[1], self.ROUNDS // 4)

        def places(node, at=()):                            # valid JSON of another shape: every value replaced
                                                            # 모양이 다른 유효한 JSON으로 모든 값을 교체한다
            for key, value in node.items() if isinstance(node, dict) else enumerate(node) if isinstance(node, list) else ():
                yield (*at, key)
                yield from places(value, (*at, key))

        for *path, last in places(table):
            for other in (None, 3, 'x', [], [1], {}, {'a': 1}):
                copy = json.loads(json.dumps(table))
                node = copy
                for key in path:
                    node = node[key]
                node[last] = other
                self.assertIn(self.run_in_process(kwmod, *command, self.write('x.json', json.dumps(copy))), (0, 1))
        archive = b'!<arch>\n' + b'a.o/'.ljust(48) + str(len(o)).encode().ljust(10) + b'`\n' + o
        self.write('good.o', o)
        self.run_mutants('x.a', archive, 7, ('stubs', '--cpu', 'rv32imc', '--keys', keys, '-o', self.path('x.S'), self.path('good.o'), '--libgcc'),
                         words=[*range(48, 68, 4), *(68 + at for at in self.places(o))])


if __name__ == '__main__':
    unittest.main()
